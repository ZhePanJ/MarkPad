#include "ui/icons.h"

#include <algorithm>
#include <cmath>

namespace markpad::ui {
namespace {

constexpr double kPi = 3.14159265358979323846;

double DegToRad(double deg)
{
    return deg * kPi / 180.0;
}

void AddArc(wxGraphicsPath& path, double scale, double ox, double oy, double cx, double cy,
            double r, double startDeg, double endDeg, bool connect)
{
    const int steps = std::max(4, static_cast<int>(std::fabs(endDeg - startDeg) / 12.0));
    for (int i = 0; i <= steps; ++i) {
        const double t = startDeg + (endDeg - startDeg) * static_cast<double>(i) / steps;
        const double px = ox + (cx + r * std::cos(DegToRad(t))) * scale;
        const double py = oy + (cy + r * std::sin(DegToRad(t))) * scale;
        if (i == 0 && !connect) {
            path.MoveToPoint(px, py);
        } else {
            path.AddLineToPoint(px, py);
        }
    }
}

wxGraphicsPath Polyline(wxGraphicsContext& gc, double scale, double ox, double oy,
                        std::initializer_list<wxPoint2DDouble> points)
{
    wxGraphicsPath path = gc.CreatePath();
    bool first = true;
    for (const wxPoint2DDouble& point : points) {
        const double x = ox + point.m_x * scale;
        const double y = oy + point.m_y * scale;
        if (first) {
            path.MoveToPoint(x, y);
            first = false;
        } else {
            path.AddLineToPoint(x, y);
        }
    }
    return path;
}

wxGraphicsPath ScaledPath(wxGraphicsContext& gc, double scale, double ox, double oy)
{
    (void)scale;
    (void)ox;
    (void)oy;
    return gc.CreatePath();
}

struct Mapper {
    double scale;
    double ox;
    double oy;

    wxGraphicsPath NewPath(wxGraphicsContext& gc) const
    {
        (void)gc;
        return ScaledPath(gc, scale, ox, oy);
    }

    void Move(wxGraphicsPath& path, double x, double y) const
    {
        path.MoveToPoint(ox + x * scale, oy + y * scale);
    }

    void Line(wxGraphicsPath& path, double x, double y) const
    {
        path.AddLineToPoint(ox + x * scale, oy + y * scale);
    }

    void Curve(wxGraphicsPath& path, double c1x, double c1y, double c2x, double c2y,
               double x, double y) const
    {
        path.AddCurveToPoint(ox + c1x * scale, oy + c1y * scale, ox + c2x * scale,
                             oy + c2y * scale, ox + x * scale, oy + y * scale);
    }

    void Circle(wxGraphicsPath& path, double cx, double cy, double r) const
    {
        AddArc(path, scale, ox, oy, cx, cy, r, 0.0, 360.0, false);
        path.CloseSubpath();
    }

    void Arc(wxGraphicsPath& path, double cx, double cy, double r, double startDeg,
             double endDeg, bool connect = false) const
    {
        AddArc(path, scale, ox, oy, cx, cy, r, startDeg, endDeg, connect);
    }
};

}  // namespace

void DrawIcon(wxGraphicsContext& gc, Icon icon, double x, double y, double size,
              const wxColour& colour, double stroke)
{
    if (size <= 0) {
        return;
    }
    const Mapper m{size / 24.0, x, y};
    wxGraphicsPath path = gc.CreatePath();
    wxGraphicsPath extra = gc.CreatePath();

    switch (icon) {
    case Icon::Folder:
        m.Move(path, 3, 7.5);
        m.Curve(path, 3, 6.4, 3.9, 5.5, 5, 5.5);
        m.Line(path, 9, 5.5);
        m.Line(path, 11, 7.5);
        m.Line(path, 19, 7.5);
        m.Curve(path, 20.1, 7.5, 21, 8.4, 21, 9.5);
        m.Line(path, 21, 18);
        m.Curve(path, 21, 19.1, 20.1, 20, 19, 20);
        m.Line(path, 5, 20);
        m.Curve(path, 3.9, 20, 3, 19.1, 3, 18);
        path.CloseSubpath();
        break;
    case Icon::File:
        m.Move(path, 14, 3.5);
        m.Line(path, 7, 3.5);
        m.Curve(path, 5.9, 3.5, 5, 4.4, 5, 5.5);
        m.Line(path, 5, 18.5);
        m.Curve(path, 5, 19.6, 5.9, 20.5, 7, 20.5);
        m.Line(path, 17, 20.5);
        m.Curve(path, 18.1, 20.5, 19, 19.6, 19, 18.5);
        m.Line(path, 19, 8.5);
        path.CloseSubpath();
        m.Move(path, 14, 3.5);
        m.Line(path, 14, 8.5);
        m.Line(path, 19, 8.5);
        m.Move(path, 8.5, 13.5);
        m.Line(path, 15.5, 13.5);
        m.Move(path, 8.5, 17);
        m.Line(path, 13.5, 17);
        break;
    case Icon::NewFile:
        m.Move(path, 14, 3.5);
        m.Line(path, 7, 3.5);
        m.Curve(path, 5.9, 3.5, 5, 4.4, 5, 5.5);
        m.Line(path, 5, 18.5);
        m.Curve(path, 5, 19.6, 5.9, 20.5, 7, 20.5);
        m.Line(path, 17, 20.5);
        m.Curve(path, 18.1, 20.5, 19, 19.6, 19, 18.5);
        m.Line(path, 19, 8.5);
        path.CloseSubpath();
        m.Move(path, 14, 3.5);
        m.Line(path, 14, 8.5);
        m.Line(path, 19, 8.5);
        m.Move(extra, 12, 10.5);
        m.Line(extra, 12, 16.5);
        m.Move(extra, 9, 13.5);
        m.Line(extra, 15, 13.5);
        break;
    case Icon::NewFolder:
        m.Move(path, 3, 7.5);
        m.Curve(path, 3, 6.4, 3.9, 5.5, 5, 5.5);
        m.Line(path, 9, 5.5);
        m.Line(path, 11, 7.5);
        m.Line(path, 19, 7.5);
        m.Curve(path, 20.1, 7.5, 21, 8.4, 21, 9.5);
        m.Line(path, 21, 18);
        m.Curve(path, 21, 19.1, 20.1, 20, 19, 20);
        m.Line(path, 5, 20);
        m.Curve(path, 3.9, 20, 3, 19.1, 3, 18);
        path.CloseSubpath();
        m.Move(extra, 12, 10.5);
        m.Line(extra, 12, 16.5);
        m.Move(extra, 9, 13.5);
        m.Line(extra, 15, 13.5);
        break;
    case Icon::Chevron:
        m.Move(path, 6, 9);
        m.Line(path, 12, 15);
        m.Line(path, 18, 9);
        break;
    case Icon::Refresh:
        m.Arc(path, 12, 12, 8, -165, 20);
        m.Move(path, 20, 11);
        m.Line(path, 20, 6.5);
        m.Line(path, 15.5, 6.5);
        m.Arc(path, 12, 12, 8, 25, 200);
        m.Move(path, 4, 13);
        m.Line(path, 4, 17.5);
        m.Line(path, 8.5, 17.5);
        break;
    case Icon::Code:
        m.Move(path, 8, 9);
        m.Line(path, 4, 12);
        m.Line(path, 8, 15);
        m.Move(path, 16, 9);
        m.Line(path, 20, 12);
        m.Line(path, 16, 15);
        m.Move(path, 13.5, 5);
        m.Line(path, 10.5, 19);
        break;
    case Icon::Eye:
        m.Move(path, 2.5, 12);
        m.Curve(path, 6, 6.5, 9.5, 6, 12, 6);
        m.Curve(path, 14.5, 6, 18, 6.5, 21.5, 12);
        m.Curve(path, 18, 17.5, 14.5, 18, 12, 18);
        m.Curve(path, 9.5, 18, 6, 17.5, 2.5, 12);
        path.CloseSubpath();
        m.Circle(extra, 12, 12, 2.6);
        break;
    case Icon::Columns:
        path.AddRoundedRectangle(m.ox + 3 * m.scale, m.oy + 4 * m.scale, 18 * m.scale,
                                 16 * m.scale, 2 * m.scale);
        m.Move(extra, 12, 4);
        m.Line(extra, 12, 20);
        break;
    case Icon::History:
        m.Arc(path, 12, 12, 8.5, -110, 185);
        m.Move(path, 3.5, 8.4);
        m.Line(path, 3.5, 3.5);
        m.Line(path, 8.4, 3.5);
        m.Move(path, 12, 7.5);
        m.Line(path, 12, 12);
        m.Line(path, 15.5, 14);
        break;
    case Icon::Branch:
        m.Circle(extra, 6, 5.5, 2.2);
        m.Arc(extra, 6, 18.5, 2.2, 0, 360);
        extra.CloseSubpath();
        m.Move(extra, 18, 6.8);
        m.Arc(extra, 18, 9, 2.2, -90, 270);
        extra.CloseSubpath();
        m.Move(path, 6, 7.7);
        m.Line(path, 6, 16.3);
        m.Move(path, 18, 11.2);
        m.Curve(path, 18, 14.4, 12.2, 13.8, 7.7, 15.8);
        break;
    case Icon::Check:
        m.Move(path, 5, 12.5);
        m.Line(path, 9.2, 16.7);
        m.Line(path, 19, 6.5);
        break;
    case Icon::Restore:
        m.Arc(path, 12, 12, 8, -30, 170);
        m.Move(path, 4, 8.6);
        m.Line(path, 4, 3.5);
        m.Line(path, 9.1, 3.5);
        m.Move(extra, 12, 8);
        m.Line(extra, 12, 12);
        m.Line(extra, 15, 13.8);
        break;
    }

    gc.SetBrush(*wxTRANSPARENT_BRUSH);
    gc.SetPen(gc.CreatePen(wxGraphicsPenInfo(colour)
                               .Width(std::max(1.0, stroke * m.scale))
                               .Cap(wxCAP_ROUND)
                               .Join(wxJOIN_ROUND)));
    gc.StrokePath(path);
    if (!extra.IsNull()) {
        gc.StrokePath(extra);
    }
}

}  // namespace markpad::ui
