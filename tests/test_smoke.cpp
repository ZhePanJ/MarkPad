#include "test_util.h"

int main()
{
    CHECK(1 + 1 == 2);
    CHECK_EQ(std::string("markpad"), std::string("markpad"));
    return TEST_MAIN_RESULT();
}
