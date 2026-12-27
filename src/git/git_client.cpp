#include "git/git_client.h"

#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

namespace markpad::git {

namespace {

void SetCloseOnExec(int fd)
{
    const int flags = ::fcntl(fd, F_GETFD);
    if (flags >= 0) {
        ::fcntl(fd, F_SETFD, flags | FD_CLOEXEC);
    }
}

void CloseIfOpen(int* fd)
{
    if (*fd >= 0) {
        ::close(*fd);
        *fd = -1;
    }
}

bool MakePipe(int fds[2])
{
    if (::pipe(fds) != 0) {
        fds[0] = -1;
        fds[1] = -1;
        return false;
    }
    SetCloseOnExec(fds[0]);
    SetCloseOnExec(fds[1]);
    return true;
}

std::string StartErrorMessage(int errorNumber)
{
    return std::string("无法启动 git：") + std::strerror(errorNumber);
}

}  // namespace

CommandResult RunGit(const std::string& repoDir, const std::vector<std::string>& args)
{
    CommandResult result;

    std::vector<std::string> fullArgs;
    fullArgs.push_back("git");
    if (!repoDir.empty()) {
        fullArgs.push_back("-C");
        fullArgs.push_back(repoDir);
    }
    fullArgs.push_back("-c");
    fullArgs.push_back("core.quotepath=false");
    for (const std::string& arg : args) {
        fullArgs.push_back(arg);
    }

    std::vector<char*> argv;
    argv.reserve(fullArgs.size() + 1);
    for (std::string& arg : fullArgs) {
        argv.push_back(arg.data());
    }
    argv.push_back(nullptr);

    int outPipe[2] = {-1, -1};
    int errPipe[2] = {-1, -1};
    int execPipe[2] = {-1, -1};
    if (!MakePipe(outPipe) || !MakePipe(errPipe) || !MakePipe(execPipe)) {
        const int errorNumber = errno;
        for (int* fd : {&outPipe[0], &outPipe[1], &errPipe[0], &errPipe[1], &execPipe[0],
                        &execPipe[1]}) {
            CloseIfOpen(fd);
        }
        result.err = StartErrorMessage(errorNumber);
        return result;
    }

    const pid_t pid = ::fork();
    if (pid < 0) {
        const int errorNumber = errno;
        for (int* fd : {&outPipe[0], &outPipe[1], &errPipe[0], &errPipe[1], &execPipe[0],
                        &execPipe[1]}) {
            CloseIfOpen(fd);
        }
        result.err = StartErrorMessage(errorNumber);
        return result;
    }

    if (pid == 0) {
        ::close(outPipe[0]);
        ::close(errPipe[0]);
        ::close(execPipe[0]);

        if (::dup2(outPipe[1], STDOUT_FILENO) < 0 || ::dup2(errPipe[1], STDERR_FILENO) < 0) {
            const int errorNumber = errno;
            (void)::write(execPipe[1], &errorNumber, sizeof(errorNumber));
            ::_exit(127);
        }
        ::close(outPipe[1]);
        ::close(errPipe[1]);

        const int devNull = ::open("/dev/null", O_RDONLY);
        if (devNull >= 0) {
            ::dup2(devNull, STDIN_FILENO);
            ::close(devNull);
        }

        ::execvp("git", argv.data());
        const int errorNumber = errno;
        (void)::write(execPipe[1], &errorNumber, sizeof(errorNumber));
        ::_exit(127);
    }

    ::close(outPipe[1]);
    ::close(errPipe[1]);
    ::close(execPipe[1]);
    outPipe[1] = -1;
    errPipe[1] = -1;
    execPipe[1] = -1;

    int execError = 0;
    int bytesRead = 0;
    do {
        bytesRead = static_cast<int>(::read(execPipe[0], &execError, sizeof(execError)));
    } while (bytesRead < 0 && errno == EINTR);
    ::close(execPipe[0]);
    execPipe[0] = -1;

    if (bytesRead == static_cast<int>(sizeof(execError))) {
        int status = 0;
        while (::waitpid(pid, &status, 0) < 0 && errno == EINTR) {
        }
        ::close(outPipe[0]);
        ::close(errPipe[0]);
        result.err = StartErrorMessage(execError);
        return result;
    }

    result.started = true;

    ::fcntl(outPipe[0], F_SETFL, ::fcntl(outPipe[0], F_GETFL) | O_NONBLOCK);
    ::fcntl(errPipe[0], F_SETFL, ::fcntl(errPipe[0], F_GETFL) | O_NONBLOCK);

    bool outOpen = true;
    bool errOpen = true;
    char buffer[8192];
    while (outOpen || errOpen) {
        struct pollfd fds[2];
        nfds_t count = 0;
        int outIndex = -1;
        int errIndex = -1;
        if (outOpen) {
            outIndex = static_cast<int>(count);
            fds[count].fd = outPipe[0];
            fds[count].events = POLLIN;
            fds[count].revents = 0;
            ++count;
        }
        if (errOpen) {
            errIndex = static_cast<int>(count);
            fds[count].fd = errPipe[0];
            fds[count].events = POLLIN;
            fds[count].revents = 0;
            ++count;
        }

        const int pollResult = ::poll(fds, count, -1);
        if (pollResult < 0) {
            if (errno == EINTR) {
                continue;
            }
            break;
        }

        for (nfds_t i = 0; i < count; ++i) {
            if (fds[i].revents == 0) {
                continue;
            }
            const bool isOut = static_cast<int>(i) == outIndex;
            const bool isErr = static_cast<int>(i) == errIndex;
            int* fd = isOut ? &outPipe[0] : &errPipe[0];
            std::string* target = isOut ? &result.out : &result.err;
            bool* openFlag = isOut ? &outOpen : &errOpen;
            if (!isOut && !isErr) {
                continue;
            }
            while (true) {
                const ssize_t n = ::read(*fd, buffer, sizeof(buffer));
                if (n > 0) {
                    target->append(buffer, static_cast<size_t>(n));
                    continue;
                }
                if (n == 0) {
                    CloseIfOpen(fd);
                    *openFlag = false;
                    break;
                }
                if (errno == EINTR) {
                    continue;
                }
                if (errno == EAGAIN || errno == EWOULDBLOCK) {
                    break;
                }
                CloseIfOpen(fd);
                *openFlag = false;
                break;
            }
        }
    }

    CloseIfOpen(&outPipe[0]);
    CloseIfOpen(&errPipe[0]);

    int status = 0;
    while (::waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            status = -1;
            break;
        }
    }

    if (status >= 0 && WIFEXITED(status)) {
        result.exitCode = WEXITSTATUS(status);
    } else if (status >= 0 && WIFSIGNALED(status)) {
        result.exitCode = 128 + WTERMSIG(status);
    } else {
        result.exitCode = -1;
    }
    return result;
}

}  // namespace markpad::git
