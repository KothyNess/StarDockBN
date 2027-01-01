#pragma once
#include <gdiplus.h>
#include "view.hpp"
namespace star {
namespace G = Gdiplus;
struct GraphicsCanvas final : Canvas {
    G::Graphics g;
    G::FontFamily face{L"Microsoft YaHei UI"};
    G::GraphicsState saved = 0;
    explicit GraphicsCanvas(HDC dc, float s) : g(dc) {
        g.Clear(color(panel));
        g.ScaleTransform(s, s);
        g.SetSmoothingMode(G::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(G::TextRenderingHintAntiAliasGridFit);
        g.SetPixelOffsetMode(G::PixelOffsetModeHalf);
    }
    static G::Color color(Color c) { return G::Color(0xff000000u | c); }
    void box(float x, float y, float w, float h, float r, Color f, Color edgeColor, Color end,
             bool vert) override {
        G::GraphicsPath path;
        float d = r * 2;
        if (d < 1) {
            path.AddRectangle(G::RectF(x, y, w, h));
        } else {
            path.AddArc(x, y, d, d, 180, 90);
            path.AddArc(x + w - d, y, d, d, 270, 90);
            path.AddArc(x + w - d, y + h - d, d, d, 0, 90);
            path.AddArc(x, y + h - d, d, d, 90, 90);
            path.CloseFigure();
        }
        if (end) {
            G::LinearGradientBrush b(G::PointF(x - 1, y - 1),
                                     G::PointF(vert ? x - 1 : x + w + 1, vert ? y + h + 1 : y - 1), color(f),
                                     color(end));
            g.FillPath(&b, &path);
        } else {
            G::SolidBrush b(color(f));
            g.FillPath(&b, &path);
        }
        if (edgeColor) {
            G::Pen pen(color(edgeColor), 1);
            g.DrawPath(&pen, &path);
        }
    }
    void line(float x, float y, float u, float v, Color f, float w) override {
        G::Pen p(color(f), w);
        p.SetLineCap(G::LineCapRound, G::LineCapRound, G::DashCapRound);
        g.DrawLine(&p, x, y, u, v);
    }
    void circle(float x, float y, float r, Color f, Color end) override {
        if (end) {
            G::LinearGradientBrush b(G::PointF(x, y - r - 1), G::PointF(x, y + r + 1), color(f), color(end));
            g.FillEllipse(&b, x - r, y - r, 2 * r, 2 * r);
        } else {
            G::SolidBrush b(color(f));
            g.FillEllipse(&b, x - r, y - r, 2 * r, 2 * r);
        }
    }
    void ring(float x, float y, float r, Color f, float w) override {
        G::Pen p(color(f), w);
        g.DrawEllipse(&p, x - r, y - r, 2 * r, 2 * r);
    }
    void poly(std::initializer_list<P> pts, Color f) override {
        G::SolidBrush b(color(f));
        G::PointF v[32];
        int n = 0;
        for (auto p : pts) {
            if (n < 32) {
                v[n++] = G::PointF(p.x, p.y);
            }
        }
        g.FillPolygon(&b, v, n);
    }
    void clip(float x, float y, float r) override {
        saved = g.Save();
        G::GraphicsPath path;
        path.AddEllipse(x - r, y - r, 2 * r, 2 * r);
        g.SetClip(&path);
    }
    void unclip() override { g.Restore(saved); }
    void text(float x, float cy, float width, const Str &s, float sz, Color f, bool b, int align) override {
        if (s.empty()) {
            return;
        }
        G::SolidBrush br(color(f));
        G::StringFormat fmt(G::StringFormat::GenericTypographic());
        fmt.SetAlignment(align == 1 ? G::StringAlignmentCenter : G::StringAlignmentNear);
        fmt.SetLineAlignment(G::StringAlignmentCenter);
        fmt.SetFormatFlags(G::StringFormatFlagsNoWrap);
        fmt.SetTrimming(G::StringTrimmingEllipsisCharacter);
        auto family = face.IsAvailable() ? &face : G::FontFamily::GenericSansSerif();
        G::Font font(family, sz, b ? G::FontStyleBold : G::FontStyleRegular, G::UnitPixel);
        g.DrawString(s.c_str(), (int)s.size(), &font, G::RectF(x, cy - sz, width, sz * 2), &fmt, &br);
    }
};
} // namespace star
