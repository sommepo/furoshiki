// SPDX-FileCopyrightText: Furoshiki contributors
// SPDX-License-Identifier: GPL-2.0-or-later

// Neo library layouts (Shelf Neo, Stage Neo, Flow Neo) and their shared 3D stage hero
// transition. Included from shelf_page.inc.

namespace {

constexpr double NeoPi = 3.14159265358979323846;
constexpr int NeoFlowCap = 16;

// Monotonic cubic-bezier(0.16, 1.0, 0.3, 1.0) easing (fast start, smooth settle, no overshoot).
double NeoEase(double x) {
    if (x <= 0.0) {
        return 0.0;
    }
    if (x >= 1.0) {
        return 1.0;
    }
    double t = x;
    for (int i = 0; i < 5; ++i) {
        const double m = 1.0 - t;
        const double bx = 3.0 * m * m * t * 0.16 + 3.0 * m * t * t * 0.30 + t * t * t;
        const double db = 3.0 * m * m * 0.16 + 6.0 * m * t * 0.14 + 3.0 * t * t * 0.70;
        if (std::fabs(db) < 1e-6) {
            break;
        }
        t = std::clamp(t - (bx - x) / db, 0.0, 1.0);
    }
    const double m = 1.0 - t;
    return 3.0 * m * m * t + 3.0 * m * t * t + t * t * t;
}

struct NeoCaseMetrics {
    double height_scale{0.92};
    double depth{20.0};
    double corner{5.5};
    QColor plastic{24, 30, 44};
};

NeoCaseMetrics NeoMetricsFor(const QString& system) {
    const QString s = system.toLower();
    if (s.contains(QStringLiteral("switch")) || s.contains(QStringLiteral("eden"))) {
        return {0.86, 14.0, 5.5, QColor(145, 22, 22)};
    }
    if (s.contains(QStringLiteral("psp")) || s.contains(QStringLiteral("ppsspp"))) {
        return {0.92, 18.0, 5.5, QColor(34, 42, 56)};
    }
    if (s.contains(QStringLiteral("ps1")) || s.contains(QStringLiteral("duck"))) {
        return {0.72, 24.0, 3.5, QColor(28, 30, 36)};
    }
    if (s.contains(QStringLiteral("dreamcast")) || s.contains(QStringLiteral("flycast"))) {
        return {0.74, 21.0, 3.5, QColor(36, 44, 58)};
    }
    if (s.contains(QStringLiteral("3ds")) || s.contains(QStringLiteral("azahar"))) {
        return {0.73, 18.0, 5.0, QColor(200, 206, 216)};
    }
    if (s.contains(QStringLiteral("vita"))) {
        return {0.80, 15.0, 5.5, QColor(24, 58, 128)};
    }
    if (s.contains(QStringLiteral("advance")) || s.contains(QStringLiteral("engine"))) {
        return {0.72, 18.0, 3.5, QColor(40, 44, 92)};
    }
    if (s.contains(QStringLiteral("wii"))) {
        return {1.00, 21.0, 5.5, QColor(222, 228, 233)};
    }
    if (s.contains(QStringLiteral("xbox"))) {
        return {1.00, 21.0, 5.5, QColor(48, 92, 30)};
    }
    if (s == QStringLiteral("playstation 3") || s == QStringLiteral("ps3")) {
        return {0.90, 18.0, 5.5, QColor(170, 178, 190)};
    }
    // PS2 / DVD standard case.
    return {1.00, 21.0, 5.5, QColor(20, 26, 38)};
}

// Draw inward-locking corner registration brackets around a bounding box.
// lock = 0: displaced diagonally outward by spread; lock = 1: locked onto corners.
void PaintNeoCornerTicks(QPainter& p, const QRectF& box, const QColor& colour, double lock, double arm = 10.0, double spread = 56.0) {
    const double t = std::clamp(lock, 0.0, 1.0);
    if (t <= 0.01) {
        return;
    }
    const double out = (1.0 - t) * spread;
    const QRectF r = box.adjusted(-6.0 - out, -6.0 - out, 6.0 + out, 6.0 + out);
    p.save();
    p.setOpacity(p.opacity() * std::clamp(t * 1.25, 0.0, 1.0));
    p.setPen(QPen(colour, 1.6, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
    p.drawLine(QPointF(r.left(), r.top()), QPointF(r.left() + arm, r.top()));
    p.drawLine(QPointF(r.left(), r.top()), QPointF(r.left(), r.top() + arm));
    p.drawLine(QPointF(r.right(), r.top()), QPointF(r.right() - arm, r.top()));
    p.drawLine(QPointF(r.right(), r.top()), QPointF(r.right(), r.top() + arm));
    p.drawLine(QPointF(r.left(), r.bottom()), QPointF(r.left() + arm, r.bottom()));
    p.drawLine(QPointF(r.left(), r.bottom()), QPointF(r.left(), r.bottom() - arm));
    p.drawLine(QPointF(r.right(), r.bottom()), QPointF(r.right() - arm, r.bottom()));
    p.drawLine(QPointF(r.right(), r.bottom()), QPointF(r.right(), r.bottom() - arm));
    p.restore();
}

struct NeoBoxParams {
    QPointF center;
    double width{200.0};
    double height{280.0};
    double depth{20.0};
    double yaw_deg{12.5};
    double pitch_deg{2.2};
    double scale{1.0};
    double breathe_y{0.0};
    double bob{0.0}; ///< How far breathe_y goes either way: the floor is under the case's lowest point
    double eye{1080.0};
    double corner{5.5};
    double refl_alpha{0.30};
    bool draw_reflection{true};
    bool draw_sides{true};
    bool light_ground{false};
    QColor body;
    QColor accent;
    QColor ground;
    QPixmap cover;
    QPixmap cover_refl;
    QPixmap spine;
    QPixmap spine_refl;
    QString fallback_label;
};

// Project and render a molded 6-face 3D game case with softened corners and optional optically
// matched 3D mirrored floor reflection. Returns the projected screen bounding rect of the case.
QRectF PaintNeoBox3D(QPainter& p, const NeoBoxParams& b) {
    const double yaw = b.yaw_deg * NeoPi / 180.0;
    const double pitch = b.pitch_deg * NeoPi / 180.0;
    const double cy = std::cos(yaw), sy = std::sin(yaw);
    const double cp = std::cos(pitch), sp = std::sin(pitch);

    struct V3 {
        double x, y, z;
    };
    const auto xform = [&](double lx, double ly, double lz) -> V3 {
        lx *= b.scale;
        ly *= b.scale;
        lz *= b.scale;
        // Rotate Y (yaw): positive yaw turns the left spine toward the viewer.
        const double rx = lx * cy + lz * sy;
        const double rz = -lx * sy + lz * cy;
        // Rotate X (pitch): positive pitch tilts top slightly backward.
        const double ry = ly * cp - rz * sp;
        const double rz2 = ly * sp + rz * cp;
        return {rx, ry, rz2};
    };
    const auto proj = [&](double lx, double ly, double lz, double y_offset) -> QPointF {
        const V3 v = xform(lx, ly, lz);
        const double f = 1.0 / std::max(0.22, 1.0 - v.z / b.eye);
        return QPointF(b.center.x() + v.x * f, b.center.y() + y_offset + v.y * f);
    };
    const auto visible = [&](double cx, double cy0, double cz, double nx, double ny, double nz) -> bool {
        const V3 c = xform(cx, cy0, cz);
        const double rnx = nx * cy + nz * sy;
        const double rnz = -nx * sy + nz * cy;
        const double rny = ny * cp - rnz * sp;
        const double rnz2 = ny * sp + rnz * cp;
        return -rnx * c.x - rny * c.y + rnz2 * (b.eye - c.z) > 0.0;
    };

    const double w2 = b.width * 0.5;
    const double h2 = b.height * 0.5;
    const double d2 = b.depth * 0.5;
    const double floor_y = h2 + 4.0;

    auto draw_quad_pixmap = [&](const QPixmap& pix, const QPolygonF& quad, double corner_r, bool flip_v, double alpha_mul) {
        if (pix.isNull()) {
            return;
        }
        const QRectF src(0, 0, pix.width(), pix.height());
        QTransform map;
        QPolygonF src_poly;
        if (flip_v) {
            src_poly << src.bottomLeft() << src.bottomRight() << src.topRight() << src.topLeft();
        } else {
            src_poly << src.topLeft() << src.topRight() << src.bottomRight() << src.bottomLeft();
        }
        if (!QTransform::quadToQuad(src_poly, quad, map)) {
            return;
        }
        p.save();
        if (alpha_mul < 0.999) {
            p.setOpacity(p.opacity() * alpha_mul);
        }
        p.setTransform(map, true);
        if (corner_r > 0.5) {
            QPainterPath clip;
            const double rx = corner_r * pix.width() / std::max(1.0, b.width);
            const double ry = corner_r * pix.height() / std::max(1.0, b.height);
            clip.addRoundedRect(src, std::min(rx, src.width() * 0.2), std::min(ry, src.height() * 0.2));
            p.setClipPath(clip, Qt::IntersectClip);
        }
        p.drawPixmap(0, 0, pix);
        p.restore();
    };

    // 1. True 3D optical mirror reflection beneath the case across the floor plane.
    if (b.draw_reflection && b.refl_alpha > 0.01) {
        // The floor stays where it is, just under the case's lowest point (bob below its rest);
        // the case is mirrored about it, so the reflection moves the other way: as the case rises
        // by d its reflection falls by d, and the two meet at the floor at the bottom of the bob.
        const double refl_gap = 2.0;
        const double mirror_offset = 2.0 * b.bob - b.breathe_y;
        const auto mproj = [&](double lx, double ly, double lz) -> QPointF {
            const double my = (h2 + refl_gap) + (h2 - ly);
            return proj(lx, my, lz, mirror_offset);
        };
        const double refl_h = b.height * 0.34;
        const double ly_top = h2 - refl_h;

        p.save();
        p.setOpacity(p.opacity() * b.refl_alpha);
        if (visible(0, 0, d2, 0, 0, 1) && !b.cover_refl.isNull()) {
            const QPolygonF rfront({mproj(-w2, h2, d2), mproj(w2, h2, d2), mproj(w2, ly_top, d2), mproj(-w2, ly_top, d2)});
            draw_quad_pixmap(b.cover_refl, rfront, 0.0, false, 1.0);
        } else if (visible(0, 0, -d2, 0, 0, -1)) {
            const QPolygonF rback({mproj(w2, h2, -d2), mproj(-w2, h2, -d2), mproj(-w2, ly_top, -d2), mproj(w2, ly_top, -d2)});
            QLinearGradient g(rback[0], rback[3]);
            g.setColorAt(0.0, Faded(b.body, 0.45));
            g.setColorAt(1.0, Faded(b.body, 0.0));
            p.setPen(Qt::NoPen);
            p.setBrush(g);
            p.drawPolygon(rback);
        }
        if (b.draw_sides && visible(-w2, 0, 0, -1, 0, 0)) {
            const QPolygonF rspine({mproj(-w2, h2, -d2), mproj(-w2, h2, d2), mproj(-w2, ly_top, d2), mproj(-w2, ly_top, -d2)});
            if (!b.spine_refl.isNull()) {
                draw_quad_pixmap(b.spine_refl, rspine, 0.0, false, 0.92);
            } else {
                QLinearGradient g(rspine[0], rspine[3]);
                g.setColorAt(0.0, Faded(b.body, 0.42));
                g.setColorAt(1.0, Faded(b.body, 0.0));
                p.setPen(Qt::NoPen);
                p.setBrush(g);
                p.drawPolygon(rspine);
            }
        }
        if (b.draw_sides && visible(w2, 0, 0, 1, 0, 0)) {
            const QPolygonF redge({mproj(w2, h2, d2), mproj(w2, h2, -d2), mproj(w2, ly_top, -d2), mproj(w2, ly_top, d2)});
            QLinearGradient g(redge[0], redge[3]);
            g.setColorAt(0.0, Faded(b.body.darker(150), 0.35));
            g.setColorAt(1.0, Faded(b.body.darker(150), 0.0));
            p.setPen(Qt::NoPen);
            p.setBrush(g);
            p.drawPolygon(redge);
        }
        p.restore();
    }

    // Soft grounded contact shadow underneath the case.
    if (b.draw_reflection) {
        const QPointF s0 = proj(-w2, floor_y, 0, b.bob);
        const QPointF s1 = proj(w2, floor_y, 0, b.bob);
        const double sw = std::max(28.0, std::hypot(s1.x() - s0.x(), s1.y() - s0.y()) * 1.08);
        const QPointF sc((s0.x() + s1.x()) * 0.5, (s0.y() + s1.y()) * 0.5 + 3.0);
        const double lift_dim = std::clamp(1.0 - std::max(0.0, b.bob - b.breathe_y) * 0.0125, 0.45, 1.0);
        QRadialGradient sg(sc, sw * 0.55);
        sg.setColorAt(0.0, QColor(0, 0, 0, static_cast<int>((b.light_ground ? 46 : 108) * lift_dim)));
        sg.setColorAt(1.0, QColor(0, 0, 0, 0));
        p.save();
        p.setPen(Qt::NoPen);
        p.setBrush(sg);
        p.drawEllipse(sc, sw * 0.55, 7.5);
        p.restore();
    }

    QRectF bounds;
    const auto add_bounds = [&](const QPolygonF& q) {
        const QRectF r = q.boundingRect();
        bounds = bounds.isNull() ? r : bounds.united(r);
    };

    // 2. Back cover face (visible during 360-degree spin).
    if (visible(0, 0, -d2, 0, 0, -1)) {
        const QPolygonF back({proj(w2, -h2, -d2, b.breathe_y), proj(-w2, -h2, -d2, b.breathe_y),
                              proj(-w2, h2, -d2, b.breathe_y), proj(w2, h2, -d2, b.breathe_y)});
        p.save();
        QLinearGradient bg(back[0], back[2]);
        bg.setColorAt(0.0, b.body.lighter(118));
        bg.setColorAt(1.0, b.body.darker(145));
        p.setPen(Qt::NoPen);
        p.setBrush(bg);
        p.drawPolygon(back);
        // Subtle inner molded inset panel on the case back.
        const QPolygonF inset({proj(w2 * 0.86, -h2 * 0.88, -d2, b.breathe_y), proj(-w2 * 0.86, -h2 * 0.88, -d2, b.breathe_y),
                               proj(-w2 * 0.86, h2 * 0.88, -d2, b.breathe_y), proj(w2 * 0.86, h2 * 0.88, -d2, b.breathe_y)});
        p.setPen(QPen(QColor(255, 255, 255, 28), 1.0));
        p.setBrush(QColor(0, 0, 0, 32));
        p.drawPolygon(inset);
        p.restore();
        add_bounds(back);
    }

    // 3. Top molded edge.
    if (b.draw_sides && visible(0, -h2, 0, 0, -1, 0)) {
        const QPolygonF top({proj(-w2, -h2, -d2, b.breathe_y), proj(w2, -h2, -d2, b.breathe_y),
                             proj(w2, -h2, d2, b.breathe_y), proj(-w2, -h2, d2, b.breathe_y)});
        p.save();
        p.setPen(Qt::NoPen);
        p.setBrush(b.body.lighter(b.light_ground ? 115 : 138));
        p.drawPolygon(top);
        p.restore();
    }

    // 4. Right open molded plastic edge.
    if (b.draw_sides && visible(w2, 0, 0, 1, 0, 0)) {
        const QPolygonF right({proj(w2, -h2, d2, b.breathe_y), proj(w2, -h2, -d2, b.breathe_y),
                               proj(w2, h2, -d2, b.breathe_y), proj(w2, h2, d2, b.breathe_y)});
        p.save();
        QLinearGradient rg(right[0], right[1]);
        rg.setColorAt(0.0, b.body.darker(145));
        rg.setColorAt(0.45, b.body.darker(220));
        rg.setColorAt(0.55, b.body.lighter(110));
        rg.setColorAt(1.0, b.body.darker(180));
        p.setPen(Qt::NoPen);
        p.setBrush(rg);
        p.drawPolygon(right);
        p.restore();
        add_bounds(right);
    }

    // 5. Left spine face.
    if (b.draw_sides && visible(-w2, 0, 0, -1, 0, 0)) {
        const QPolygonF spine_q({proj(-w2, -h2, -d2, b.breathe_y), proj(-w2, -h2, d2, b.breathe_y),
                                 proj(-w2, h2, d2, b.breathe_y), proj(-w2, h2, -d2, b.breathe_y)});
        if (!b.spine.isNull()) {
            draw_quad_pixmap(b.spine, spine_q, 2.0, false, 1.0);
        } else {
            p.save();
            p.setPen(Qt::NoPen);
            p.setBrush(b.body.darker(118));
            p.drawPolygon(spine_q);
            p.restore();
        }
        // Subtle cylindrical spine wrap highlight + hinge crease.
        p.save();
        QLinearGradient wrap(spine_q[0], spine_q[1]);
        wrap.setColorAt(0.0, QColor(0, 0, 0, 48));
        wrap.setColorAt(0.28, QColor(255, 255, 255, 26));
        wrap.setColorAt(0.75, QColor(0, 0, 0, 12));
        wrap.setColorAt(1.0, QColor(0, 0, 0, 58));
        p.setPen(Qt::NoPen);
        p.setBrush(wrap);
        p.drawPolygon(spine_q);
        p.restore();
        add_bounds(spine_q);
    }

    // 6. Front cover face (molded lip + rounded sleeve artwork + gentle specular highlight).
    if (visible(0, 0, d2, 0, 0, 1)) {
        const QPolygonF front({proj(-w2, -h2, d2, b.breathe_y), proj(w2, -h2, d2, b.breathe_y),
                               proj(w2, h2, d2, b.breathe_y), proj(-w2, h2, d2, b.breathe_y)});
        // Outer molded plastic bevel slightly under the sleeve art.
        QTransform map;
        const QRectF card(0, 0, b.width, b.height);
        if (QTransform::quadToQuad(QPolygonF(card), front, map)) {
            p.save();
            p.setTransform(map, true);
            QPainterPath outer;
            outer.addRoundedRect(card, b.corner, b.corner);
            p.setPen(Qt::NoPen);
            p.setBrush(b.body.darker(128));
            p.drawPath(outer);

            const QRectF art_rect = card.adjusted(1.5, 2.0, -2.0, -2.0);
            QPainterPath inner;
            inner.addRoundedRect(art_rect, std::max(2.0, b.corner - 1.5), std::max(2.0, b.corner - 1.5));
            p.setClipPath(inner, Qt::IntersectClip);
            if (!b.cover.isNull()) {
                p.drawPixmap(art_rect, b.cover, QRectF(b.cover.rect()));
            } else {
                p.fillRect(art_rect, b.body);
            }
            // Spine crease shadow on the left edge + gentle angled sleeve sheen.
            QLinearGradient crease(art_rect.left(), 0, art_rect.left() + 10.0, 0);
            crease.setColorAt(0.0, QColor(0, 0, 0, 56));
            crease.setColorAt(0.35, QColor(255, 255, 255, 22));
            crease.setColorAt(1.0, QColor(0, 0, 0, 0));
            p.fillRect(QRectF(art_rect.left(), art_rect.top(), 10.0, art_rect.height()), crease);

            const double sheen_shift = std::sin(yaw) * 0.35;
            QLinearGradient sheen(art_rect.left(), art_rect.top(), art_rect.right(), art_rect.bottom());
            sheen.setColorAt(0.0, QColor(255, 255, 255, 24));
            sheen.setColorAt(std::clamp(0.32 + sheen_shift, 0.1, 0.85), QColor(255, 255, 255, 6));
            sheen.setColorAt(1.0, QColor(0, 0, 0, 26));
            p.fillRect(art_rect, sheen);

            // Soft top rim highlight so the plastic edge catches studio light without harsh borders.
            p.setClipping(false);
            p.setPen(QPen(QColor(255, 255, 255, b.light_ground ? 75 : 44), 1.0));
            p.setBrush(Qt::NoBrush);
            p.drawPath(outer);
            p.restore();
        }
        add_bounds(front);
    }

    return bounds;
}

} // namespace

QPixmap HomeWindow::NeoSpineRefl(const Game& game, QSizeF device_size) {
    const QPixmap spine = FlowSpine(game, device_size);
    if (spine.isNull()) {
        return {};
    }
    const QString key = QStringLiteral("neo_srefl\n") + game.id + QLatin1Char('\n') + QString::number(spine.cacheKey());
    auto at = flow_covers.find(key);
    if (at == flow_covers.end()) {
        const QImage src = spine.toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
        const int deep = std::max(4, src.height() * 34 / 100);
        QImage mirror = src.mirrored(false, true).copy(0, 0, src.width(), deep);
        QPainter fade(&mirror);
        fade.setCompositionMode(QPainter::CompositionMode_DestinationIn);
        QLinearGradient ramp(0, 0, 0, deep);
        ramp.setColorAt(0, QColor(0, 0, 0, 128));
        ramp.setColorAt(1, QColor(0, 0, 0, 0));
        fade.fillRect(mirror.rect(), ramp);
        fade.end();
        if (flow_covers.size() > 260) {
            flow_covers.clear();
        }
        at = flow_covers.insert(key, {QPixmap::fromImage(mirror), QPixmap()});
    }
    return at->first;
}

QPixmap HomeWindow::NeoResting(const Game& game, const QSizeF& size, const QColor& plastic, bool light_ground, double device) {
    const QPixmap spine = ShelfSpine(game);
    const QString key = QStringLiteral("%1\n%2\n%3x%4\n%5\n%6").arg(game.id).arg(spine.cacheKey()).arg(size.width()).arg(size.height()).arg(device).arg(light_ground);
    if (const auto kept = neo_resting.constFind(key); kept != neo_resting.constEnd()) {
        return *kept;
    }
    QColor tint;
    CaseSpine(game, 8, &tint);
    const QPixmap face = FlowSpine(game, size * device), below = NeoSpineRefl(game, size * device);
    const QRectF box(QPointF(0, 0), size);
    const double gap = 2.0, reach = size.height() * 0.14; // the floor's reflection under it
    QPixmap made(static_cast<int>(std::ceil(size.width() * device)), static_cast<int>(std::ceil((size.height() + gap + reach) * device)));
    made.fill(Qt::transparent);
    QPainter p(&made);
    p.setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    p.scale(device, device);
    if (!below.isNull()) {
        p.setOpacity(light_ground ? 0.14 : 0.24);
        p.drawPixmap(QRectF(0, size.height() + gap, size.width(), reach), below, QRectF(below.rect()));
        p.setOpacity(1.0);
    }
    QPainterPath corners;
    corners.addRoundedRect(box, 3.0, 3.0);
    p.setClipPath(corners);
    if (!face.isNull()) {
        p.drawPixmap(box, face, QRectF(face.rect()));
    } else {
        p.fillRect(box, tint.isValid() ? tint : plastic);
    }
    QLinearGradient wrap(box.left(), 0, box.right(), 0);
    wrap.setColorAt(0.0, QColor(255, 255, 255, 28));
    wrap.setColorAt(0.25, QColor(255, 255, 255, 0));
    wrap.setColorAt(1.0, QColor(0, 0, 0, 48));
    p.fillRect(box, wrap);
    p.end();
    if (neo_resting.size() > 160) {
        neo_resting.clear();
    }
    return *neo_resting.insert(key, made);
}

void HomeWindow::NeoResetShelf() {
    neo_active = -1;
    neo_spines.clear();
    neo_cam_x = 0.0;
    neo_cam_to = 0.0;
    neo_dwell_idx = -1;
    neo_dwell_s = 0.0;
    neo_pop_alpha = 0.0;
    neo_stage_rows.clear();
    neo_flow_bg = QImage();
    neo_flow_bg_key.clear();
}

void HomeWindow::NeoSelectShelf(int idx, bool play_sound) {
    const int total = static_cast<int>(ShelfTitles().size()) + AddSpine();
    if (idx < 0 || idx >= total) {
        return;
    }
    if (neo_active == idx) {
        return;
    }
    if (neo_active >= 0) {
        auto& prev = neo_spines[neo_active];
        prev.from = prev.pull;
        prev.to = 0.0;
        prev.elapsed = 0.0;
        prev.duration = 0.70;
    }
    neo_active = idx;
    shelf_choice = idx;
    auto& cur = neo_spines[idx];
    cur.from = cur.pull;
    cur.to = 1.0;
    cur.elapsed = 0.0;
    cur.duration = 0.50;
    neo_dwell_idx = idx;
    neo_dwell_s = 0.0;
    if (play_sound) {
        sounds.Play(Sound::Move);
    }
    update();
}

void HomeWindow::NeoPrepareStageBlur() {
    if (!overlay_blur || !isVisible()) {
        neo_stage_bg = QImage();
        return;
    }
    neo_hide_flying = true;
    QImage snap = ShelfSnapshot();
    neo_hide_flying = false;
    if (snap.isNull()) {
        neo_stage_bg = QImage();
        return;
    }
    // Downscale once and apply Paint::Blur so full-screen 3D spin runs with zero per-frame blur cost.
    const QSize small(std::max(160, snap.width() / 4), std::max(90, snap.height() / 4));
    QImage blurred = snap.scaled(small, Qt::IgnoreAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_ARGB32_Premultiplied);
    Paint::Blur(blurred, 4.5);
    neo_stage_bg = blurred;
}

bool HomeWindow::NeoMoving() {
    if (!IsNeoLayout()) {
        return false;
    }
    if (ReaderUi::ReducedMotion() || playing_game || !running.isEmpty() || !isVisible() || isMinimized() ||
        shelf_pages || shelf_stats || wizard_on) {
        return false;
    }
    if (neo_stage_p != neo_stage_to) {
        return true;
    }
    if (shelf_stage && (std::fabs(neo_tilt_tx - neo_tilt_x) > 0.02 || std::fabs(neo_tilt_ty - neo_tilt_y) > 0.02)) {
        return true;
    }
    if (shelf_layout == 4) {
        if (neo_list_pos != neo_list_to) {
            return true;
        }
        return std::any_of(neo_stage_rows.cbegin(), neo_stage_rows.cend(), [](const NeoPullState& row) { return row.pull != row.to; });
    }
    if (shelf_layout == 5) {
        return neo_flow_pos != neo_flow_step;
    }
    if (shelf_layout == 3) {
        const bool has_card = !neo_side && !shelf_stage && neo_active >= 0 && neo_active < static_cast<int>(ShelfTitles().size());
        if (has_card && neo_pop_alpha < 1.0) {
            return true; // the wait before the info card, and the card as it comes
        }
        for (auto it = neo_spines.cbegin(); it != neo_spines.cend(); ++it) {
            if (it->pull != it->to) {
                return true;
            }
        }
        if (std::fabs(neo_cam_to - neo_cam_x) > 0.25 || (!has_card && neo_pop_alpha > 0.004)) {
            return true;
        }
    }
    return false;
}

bool HomeWindow::NeoSwaying() {
    return IsNeoLayout() && !ReaderUi::ReducedMotion() && !shelf_pages && !shelf_stats && !wizard_on && !neo_sway_area.isEmpty() && !NeoMoving();
}

/// Where a case and its reflection are drawn as the case sways.
QRectF NeoSwayOf(const QRectF& bounds) {
    return bounds.adjusted(-30, -20, 30, bounds.height() * 0.36 + 30);
}

bool HomeWindow::NeoStep(double dt) {
    if (!IsNeoLayout()) {
        neo_layout_seen = -1;
        return false;
    }
    const bool still = ReaderUi::ReducedMotion();
    const int count = static_cast<int>(ShelfTitles().size());
    const int total = count + AddSpine();

    if (neo_layout_seen != shelf_layout || neo_section_seen != shelf_section) {
        const bool layout_changed = neo_layout_seen != shelf_layout;
        neo_layout_seen = shelf_layout;
        neo_section_seen = shelf_section;
        NeoResetShelf();
        neo_list_pos = std::clamp(shelf_choice - 3, 0, std::max(0, total - 7));
        neo_list_from = neo_list_pos;
        neo_list_to = neo_list_pos;
        neo_list_elapsed = 1.0;
        neo_flow_step = shelf_choice;
        neo_flow_pos = shelf_choice;
        neo_flow_from = shelf_choice;
        neo_flow_elapsed = 1.0;
        if (layout_changed) {
            neo_stage_p = shelf_stage ? 1.0 : 0.0;
            neo_stage_from = neo_stage_p;
            neo_stage_to = neo_stage_p;
            neo_stage_elapsed = 1.0;
        }
        if (shelf_layout == 4 && shelf_choice >= 0 && shelf_choice < total) {
            auto& row = neo_stage_rows[shelf_choice];
            row.pull = 1.0;
            row.from = 1.0;
            row.to = 1.0;
            row.elapsed = 1.0;
        }
    }

    bool active_motion = false;

    // Shared 360-degree full-screen Stage transition progress.
    const double want_stage = shelf_stage ? 1.0 : 0.0;
    if (want_stage != neo_stage_to) {
        neo_stage_from = neo_stage_p;
        neo_stage_to = want_stage;
        neo_stage_elapsed = 0.0;
        neo_stage_opening = shelf_stage;
    }
    const double stage_dur = neo_stage_opening ? 0.80 : 0.42;
    if (neo_stage_p != neo_stage_to) {
        if (still) {
            neo_stage_p = neo_stage_to;
        } else {
            neo_stage_elapsed += dt;
            const double u = std::clamp(neo_stage_elapsed / stage_dur, 0.0, 1.0);
            neo_stage_p = neo_stage_from + (neo_stage_to - neo_stage_from) * NeoEase(u);
            if (u >= 1.0) {
                neo_stage_p = neo_stage_to;
            }
            active_motion = true;
        }
    }
    if (neo_stage_p <= 0.001 && !shelf_stage) {
        neo_stage_bg = QImage();
    }

    // Smooth interactive hover tilt for the 3D Stage hero box.
    const double tilt_decay = still ? 1.0 : (1.0 - std::exp(-dt * 10.0));
    neo_tilt_x += (neo_tilt_tx - neo_tilt_x) * tilt_decay;
    neo_tilt_y += (neo_tilt_ty - neo_tilt_y) * tilt_decay;

    // Shelf Neo per-spine monotonic cubic pull-out + 0.25s dwell popup + camera pan.
    if (shelf_layout == 3) {
        for (auto it = neo_spines.begin(); it != neo_spines.end();) {
            if (it->pull != it->to) {
                if (still) {
                    it->pull = it->to;
                } else {
                    it->elapsed += dt;
                    const double u = std::clamp(it->elapsed / std::max(0.05, it->duration), 0.0, 1.0);
                    it->pull = it->from + (it->to - it->from) * NeoEase(u);
                    if (u >= 1.0) {
                        it->pull = it->to;
                    }
                    active_motion = true;
                }
            }
            if (it->pull <= 0.0005 && it->to == 0.0) {
                it = neo_spines.erase(it);
            } else {
                ++it;
            }
        }
        if (still) {
            neo_cam_x = neo_cam_to;
        } else {
            neo_cam_x += (neo_cam_to - neo_cam_x) * (1.0 - std::exp(-dt * 11.0));
            if (std::fabs(neo_cam_to - neo_cam_x) < 0.2) {
                neo_cam_x = neo_cam_to;
            } else {
                active_motion = true;
            }
        }
        if (neo_side && neo_active < 0 && total > 0) {
            // Beside the panel a game is always in hand: the one chosen before.
            NeoSelectShelf(std::clamp(shelf_choice, 0, total - 1), false);
        }
        const bool show_pop = !neo_side && neo_active >= 0 && neo_active < count && !shelf_stage && !shelf_pages && !shelf_stats && !wizard_on;
        if (show_pop && neo_dwell_idx == neo_active) {
            neo_dwell_s += dt;
        } else {
            neo_dwell_s = 0.0;
        }
        const double pop_target = (show_pop && neo_dwell_s >= 0.25) ? 1.0 : 0.0;
        if (still) {
            neo_pop_alpha = pop_target;
        } else {
            neo_pop_alpha += (pop_target - neo_pop_alpha) * (1.0 - std::exp(-dt * (pop_target > 0.5 ? 12.0 : 18.0)));
            if (std::fabs(pop_target - neo_pop_alpha) < 0.003) {
                neo_pop_alpha = pop_target;
            } else {
                active_motion = true;
            }
        }
    }

    // Stage Neo monotonic cubic per-row spine pull-out & scroll.
    if (shelf_layout == 4) {
        const double want_list = std::clamp(shelf_choice - 3, 0, std::max(0, total - 7));
        if (std::fabs(want_list - neo_list_to) > 0.01) {
            neo_list_from = neo_list_pos;
            neo_list_to = want_list;
            neo_list_elapsed = 0.0;
        }
        if (neo_list_pos != neo_list_to) {
            if (still) {
                neo_list_pos = neo_list_to;
            } else {
                neo_list_elapsed += dt;
                const double u = std::clamp(neo_list_elapsed / 0.42, 0.0, 1.0);
                neo_list_pos = neo_list_from + (neo_list_to - neo_list_from) * NeoEase(u);
                if (u >= 1.0) {
                    neo_list_pos = neo_list_to;
                }
                active_motion = true;
            }
        }
        // Keep selected row pulled out and retract previously active rows independently.
        for (auto it = neo_stage_rows.begin(); it != neo_stage_rows.end(); ++it) {
            const double target = (it.key() == shelf_choice) ? 1.0 : 0.0;
            if (it->to != target) {
                it->from = it->pull;
                it->to = target;
                it->elapsed = 0.0;
                it->duration = target > 0.5 ? 0.50 : 0.70;
            }
        }
        if (shelf_choice >= 0 && shelf_choice < total && !neo_stage_rows.contains(shelf_choice)) {
            auto& row = neo_stage_rows[shelf_choice];
            row.from = 0.0;
            row.to = 1.0;
            row.elapsed = 0.0;
            row.duration = 0.50;
        }
        for (auto it = neo_stage_rows.begin(); it != neo_stage_rows.end();) {
            if (it->pull != it->to) {
                if (still) {
                    it->pull = it->to;
                } else {
                    it->elapsed += dt;
                    const double u = std::clamp(it->elapsed / std::max(0.05, it->duration), 0.0, 1.0);
                    it->pull = it->from + (it->to - it->from) * NeoEase(u);
                    if (u >= 1.0) {
                        it->pull = it->to;
                    }
                    active_motion = true;
                }
            }
            if (it->pull <= 0.0005 && it->to == 0.0) {
                it = neo_stage_rows.erase(it);
            } else {
                ++it;
            }
        }
    }

    // Flow Neo endless wrap-around monotonic orbital transition.
    if (shelf_layout == 5) {
        // The ring always turns to the game in hand. shelf_choice is also changed by the game
        // page's next and previous game, a click on a game page's list, and the library being
        // read again; any of those left the ring centred on another game than the title named.
        if (total > 0 && shelf_choice >= 0 && shelf_choice < total) {
            const int at = (static_cast<int>(std::lround(neo_flow_step)) % total + total) % total;
            if (at != shelf_choice) {
                int d = (shelf_choice - at) % total;
                if (d > total / 2) {
                    d -= total;
                }
                if (d < -total / 2) {
                    d += total;
                }
                neo_flow_from = neo_flow_pos;
                neo_flow_step += d;
                neo_flow_elapsed = 0.0;
            }
        }
        if (neo_flow_pos != neo_flow_step) {
            if (still) {
                neo_flow_pos = neo_flow_step;
            } else {
                neo_flow_elapsed += dt;
                const double u = std::clamp(neo_flow_elapsed / 0.54, 0.0, 1.0);
                neo_flow_pos = neo_flow_from + (neo_flow_step - neo_flow_from) * NeoEase(u);
                if (u >= 1.0) {
                    neo_flow_pos = neo_flow_step;
                }
                active_motion = true;
            }
        }
    }

    return active_motion || NeoMoving();
}

void HomeWindow::PaintLibraryShelfNeo(QPainter& p) {
    const ShelfLook& l = *shelf_look;
    const bool light_ground = l.ground.lightness() > 140;
    const QList<ShelfTitle>& titles = ShelfTitles();
    const int count = static_cast<int>(titles.size());
    const int total = count + AddSpine();
    const QStringList sections = ShelfSections();
    const QFont small = ShelfFont(l.mono, 11, 0.14);
    const QFont tiny = ShelfFont(l.mono, 9.5, 0.14);
    const QFont mono = ShelfFont(l.mono, 11.5, 0.06);
    const double shelf_right = ShelfRight - FloorColumn;
    const double view_w = shelf_right - ShelfLeft;
    const double floor_y = ShelfBottom - 34.0;
    const double max_case_h = 368.0;
    const double device = p.worldTransform().m11() * (p.device() != nullptr ? p.device()->devicePixelRatioF() : 1.0);

    p.save();
    p.translate(tab_body_dx, 0);

    // Compute exact live perspective-projected non-clipping horizontal footprints for every slot.
    struct SlotGeom {
        double h{};
        double sw{};
        double cw{};
        double pull{};
        double yaw_deg{};
        double slot_w{};
        double x{};
        NeoCaseMetrics metrics;
    };
    QList<SlotGeom> geoms(total);
    const double gap = 5.0;
    double cursor_x = 0.0;
    for (int i = 0; i < total; ++i) {
        SlotGeom& g = geoms[i];
        if (i < count) {
            const Game& game = titles[i].game;
            g.metrics = NeoMetricsFor(titles[i].system);
            g.h = std::round(max_case_h * g.metrics.height_scale);
            const CaseShape& shape = CaseShapeOf(game);
            const double sp_aspect = shape.spine > 0 ? shape.spine : 0.088;
            g.sw = std::clamp(g.h * std::max(0.080, sp_aspect), 28.0, 42.0);
            const double cv_aspect = shape.cover > 0 ? shape.cover : 0.71;
            g.cw = std::round(g.h * std::clamp(cv_aspect, 0.56, 1.12));
        } else {
            g.metrics = {0.86, 16.0, 5.0, l.raised};
            g.h = std::round(max_case_h * 0.86);
            g.sw = 34.0;
            g.cw = 180.0;
        }
        g.pull = neo_spines.value(i).pull;
        g.yaw_deg = g.pull * 20.0; // subtle 20-degree peek angle
        const double yaw_rad = g.yaw_deg * NeoPi / 180.0;
        const double eye = 1080.0;
        const double lift_z = g.pull * 28.0;
        // Compute exact projected right edge of spine and peeking cover (cover extends along -z
        // into the shelf so perspective foreshortens its far edge cleanly without clipping).
        const double sp_rx = g.sw * std::cos(yaw_rad);
        const double sp_rz = g.sw * std::sin(yaw_rad) + lift_z;
        const double sp_right = sp_rx / std::max(0.25, 1.0 - sp_rz / eye);
        double right_edge = sp_right;
        if (g.pull > 0.005) {
            const double cv_rx = g.sw * std::cos(yaw_rad) + g.cw * std::sin(yaw_rad);
            const double cv_rz = g.sw * std::sin(yaw_rad) - g.cw * std::cos(yaw_rad) + lift_z;
            const double cv_right = cv_rx / std::max(0.25, 1.0 - cv_rz / eye);
            right_edge = std::max(sp_right, cv_right) + 6.0;
        }
        g.slot_w = std::max(g.sw, right_edge);
        g.x = cursor_x;
        cursor_x += g.slot_w + gap;
    }
    const double total_w = std::max(0.0, cursor_x - gap);

    // With few games the spines fill little of the width: the shelf then takes the left half and
    // the chosen game stands beside it (PaintShelfNeoPanel). Decided on the spines at rest, with
    // room for one pulled out, so that choosing a game never changes the layout.
    double rest_w = 0.0, peek = 0.0;
    for (const SlotGeom& g : geoms) {
        rest_w += g.sw + gap;
        peek = std::max(peek, g.cw * 0.36 + 10.0);
    }
    rest_w = std::max(0.0, rest_w - gap);
    const double half = std::round(view_w * 0.5);
    neo_side = count > 0 && rest_w + peek <= half - 24.0;
    const double shelf_w = neo_side ? half : view_w;
    const double shelf_dx = neo_side ? std::max(0.0, std::round((shelf_w - total_w) * 0.5)) : 0.0;

    // The camera holds still while the peeked spine is inside the middle of the shelf, and pans
    // only as far as needed once it comes within 6% of either end. The spine's extent counts
    // its cover pulled out in full, so that the peek growing does not itself move the camera.
    if (total_w <= shelf_w) {
        neo_cam_to = 0.0;
    } else if (neo_active >= 0 && neo_active < total) {
        const SlotGeom& ag = geoms[neo_active];
        const double margin = std::round(shelf_w * 0.06);
        const double left = ag.x;
        const double right = ag.x + ag.sw + ag.cw * 0.36 + 10.0;
        double to = neo_cam_to;
        if (left - to < margin) {
            to = left - margin;
        } else if (right - to > shelf_w - margin) {
            to = right - (shelf_w - margin);
        }
        neo_cam_to = std::clamp(to, 0.0, total_w - shelf_w);
    } else {
        neo_cam_to = std::clamp(neo_cam_to, 0.0, total_w - shelf_w);
    }

    // Shelf viewport clip + subtle vertical lift transition when switching console.
    p.save();
    p.setClipRect(QRectF(ShelfLeft - 10, 68, shelf_w + 20, ShelfBottom - 62));
    p.translate(0, shelf_shift);
    p.setOpacity(p.opacity() * shelf_fade);

    // Subtle studio floor rule under the cases.
    p.fillRect(QRectF(ShelfLeft, floor_y + 1.0, shelf_w, 1.0), Faded(l.rule, 0.55));

    // Paint resting spines first, and any currently peeking spine(s) on top sorted by pull.
    QList<int> order;
    order.reserve(total);
    for (int i = 0; i < total; ++i) {
        const double sx = ShelfLeft + shelf_dx + geoms[i].x - neo_cam_x;
        if (sx + geoms[i].slot_w >= ShelfLeft - 40 && sx <= ShelfLeft + shelf_w + 40) {
            order.append(i);
        }
    }
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        return geoms[a].pull < geoms[b].pull;
    });

    for (const int i : order) {
        const SlotGeom& g = geoms[i];
        const double sx = ShelfLeft + shelf_dx + g.x - neo_cam_x;
        const double top_y = floor_y - g.h;
        const bool is_active = (i == neo_active);
        const bool stage_active = shelf_stage || neo_stage_p > 0.002;
        double slot_vis = 1.0;
        if (i == shelf_choice && (neo_hide_flying || stage_active)) {
            if (neo_hide_flying) {
                continue;
            }
            const double land = std::clamp(neo_stage_p / 0.14, 0.0, 1.0);
            slot_vis = 1.0 - land;
            if (slot_vis <= 0.004) {
                continue;
            }
        } else if (i == shelf_choice) {
            neo_origin_center = QPointF(sx + g.slot_w * 0.5, floor_y - g.h * 0.5 - g.pull * 5.0);
            neo_origin_h = g.h;
            neo_origin_yaw = -g.yaw_deg;
        }
        p.save();
        if (i < count) {
            slot_vis *= BoxAlpha(titles[i].game, g.pull);
        }
        if (slot_vis < 0.999) {
            p.setOpacity(p.opacity() * slot_vis);
        }

        // Jiten difficulty stripe above the spine (no decorative spine numbers).
        if (i < count) {
            const Home::Jiten::Figures figs = RecordOf(titles[i].game.id).figures;
            if (figs.Known()) {
                const QColor jb = figs.difficulty < 1.5 ? QColor(52, 211, 153)
                                  : figs.difficulty < 2.5 ? QColor(96, 165, 250)
                                  : figs.difficulty < 3.5 ? QColor(251, 191, 36)
                                                          : QColor(248, 113, 113);
                p.fillRect(QRectF(sx + g.sw * 0.5 - 6.0, top_y - 7.0, 12.0, 2.5), jb);
            }
            const ReadBy how = HowRead(titles[i].game);
            PutReadBy(p, tiny, sx + g.sw * 0.5, top_y - 13.0, how, ReadColour(how), l.muted, false, 1e9, true);
            if (ResumeSaved(titles[i].game) > 0) {
                // Quit with its place kept: the ribbon over that mark.
                PutResumeMark(p, tiny, sx + g.sw * 0.5, top_y - 28.0, l.ink, true);
            }
        } else {
            Put(p, tiny, sx + g.sw * 0.5, top_y - 10.0, QStringLiteral("＋"), is_active ? SmallAccent(ColoursOf(l)) : Faded(l.muted, 0.78), 2);
        }

        if (i < count) {
            const Game& game = titles[i].game;

            if (g.pull <= 0.006) {
                // Resting spine standing flat on the shelf: one picture, copied pixel for pixel.
                const QRectF srect(sx, top_y, g.sw, g.h);
                const QPixmap resting = NeoResting(game, srect.size(), g.metrics.plastic, light_ground, device);
                const double ratio = p.device() != nullptr ? p.device()->devicePixelRatioF() : 1.0;
                const QPointF at = p.worldTransform().map(srect.topLeft()) * ratio;
                p.save();
                p.setWorldTransform(QTransform::fromScale(1 / ratio, 1 / ratio));
                p.drawPixmap(QPointF(std::round(at.x()), std::round(at.y())), resting);
                p.restore();
                shelf_hits.append({srect.adjusted(-2, -14, 2, 4), 1, i});
            } else {
                QColor tint;
                CaseSpine(game, 8, &tint);
                const QColor body = tint.isValid() ? tint : g.metrics.plastic;
                const QPixmap spine_pix = FlowSpine(game, QSizeF(g.sw, g.h) * device);
                const QPixmap spine_refl = NeoSpineRefl(game, QSizeF(g.sw, g.h) * device);
                // Peeking 3D spine + edge-to-edge cover face pivoted around its left spine edge.
                // Spine sits at lz=0 (lx in [0..sw]); cover extends backward into the shelf along -z
                // (lz in [0..-cw]) so turning the spine left reveals the front cover with natural
                // perspective foreshortening and zero neighbor clipping.
                const QPair<QPixmap, QPixmap> cov = FlowCover(game, QSizeF(g.cw, g.h) * device);
                const double yaw_rad = g.yaw_deg * NeoPi / 180.0;
                const double cy = std::cos(yaw_rad), sy = std::sin(yaw_rad);
                const double eye = 1080.0;
                const double lift_z = g.pull * 28.0;
                const double lift_y = -g.pull * 5.0;
                const auto p3 = [&](double lx, double ly, double lz) -> QPointF {
                    const double rx = lx * cy - lz * sy;
                    const double rz = lx * sy + lz * cy + lift_z;
                    const double f = 1.0 / std::max(0.25, 1.0 - rz / eye);
                    return QPointF(sx + rx * f, floor_y - g.h * 0.5 + lift_y + ly * f);
                };
                const double h2 = g.h * 0.5;
                // Spine quad (front-left) and cover quad (extending into -z from spine's right hinge).
                const QPolygonF sq({p3(0, -h2, 0), p3(g.sw, -h2, 0), p3(g.sw, h2, 0), p3(0, h2, 0)});
                const QPolygonF cq({p3(g.sw, -h2, 0), p3(g.sw, -h2, -g.cw), p3(g.sw, h2, -g.cw), p3(g.sw, h2, 0)});

                // Live 3D matched floor reflection for both spine and peeking cover.
                const double rreach = g.h * 0.17;
                const double rtop = h2 + 3.0 + g.pull * 4.0;
                const QPolygonF rsq({p3(0, rtop, 0), p3(g.sw, rtop, 0), p3(g.sw, rtop + rreach, 0), p3(0, rtop + rreach, 0)});
                const QPolygonF rcq({p3(g.sw, rtop, 0), p3(g.sw, rtop, -g.cw), p3(g.sw, rtop + rreach, -g.cw), p3(g.sw, rtop + rreach, 0)});
                auto draw_poly = [&](const QPixmap& pix, const QPolygonF& quad, double corner_r, double op) {
                    if (pix.isNull()) {
                        return;
                    }
                    QTransform m;
                    const QRectF sr(0, 0, pix.width(), pix.height());
                    if (!QTransform::quadToQuad(QPolygonF(sr), quad, m)) {
                        return;
                    }
                    p.save();
                    p.setOpacity(p.opacity() * op);
                    p.setTransform(m, true);
                    if (corner_r > 0.5) {
                        QPainterPath cp;
                        cp.addRoundedRect(sr, corner_r * pix.width() / std::max(1.0, g.cw), corner_r * pix.height() / std::max(1.0, g.h));
                        p.setClipPath(cp, Qt::IntersectClip);
                    }
                    p.drawPixmap(0, 0, pix);
                    p.restore();
                };
                draw_poly(spine_refl, rsq, 0.0, light_ground ? 0.15 : 0.28);
                draw_poly(cov.second, rcq, 0.0, light_ground ? 0.14 : 0.25);

                // Draw cover face first (behind spine seam), then spine face cleanly over the hinge.
                if (!cov.first.isNull()) {
                    draw_poly(cov.first, cq, g.metrics.corner, 1.0);
                } else {
                    p.save();
                    p.setPen(Qt::NoPen);
                    p.setBrush(body);
                    p.drawPolygon(cq);
                    p.restore();
                }
                // Soft cover shading + molded highlight.
                p.save();
                QLinearGradient cshade(cq[0], cq[1]);
                cshade.setColorAt(0.0, QColor(0, 0, 0, 52));
                cshade.setColorAt(0.12, QColor(255, 255, 255, 16));
                cshade.setColorAt(1.0, QColor(0, 0, 0, 22));
                p.setPen(Qt::NoPen);
                p.setBrush(cshade);
                p.drawPolygon(cq);
                p.restore();

                if (!spine_pix.isNull()) {
                    draw_poly(spine_pix, sq, 0.0, 1.0);
                } else {
                    p.save();
                    p.setPen(Qt::NoPen);
                    p.setBrush(body.darker(115));
                    p.drawPolygon(sq);
                    p.restore();
                }
                p.save();
                QLinearGradient sshade(sq[0], sq[1]);
                sshade.setColorAt(0.0, QColor(255, 255, 255, 28));
                sshade.setColorAt(0.3, QColor(255, 255, 255, 0));
                sshade.setColorAt(1.0, QColor(0, 0, 0, 52));
                p.setPen(Qt::NoPen);
                p.setBrush(sshade);
                p.drawPolygon(sq);
                p.restore();

                const QRectF hit_rect = sq.boundingRect().united(cq.boundingRect());
                shelf_hits.append({hit_rect.adjusted(-2, -14, 2, 4), 1, i});
            }
        } else {
            // "+ ADD GAME" spine at the end of the shelf.
            const QRectF box(sx, top_y, g.sw, g.h);
            p.save();
            p.setPen(QPen(is_active ? l.accent : Faded(l.rule, 0.9), 1.0, Qt::DashLine));
            p.setBrush(Faded(l.raised, is_active ? 0.85 : 0.45));
            p.drawRoundedRect(box, 3.0, 3.0);
            const QFont face = ShelfFont(l.display, 12.0, 0.08);
            p.translate(box.center().x(), box.top() + 34.0);
            p.rotate(90);
            Put(p, face, 0, 4.0, QStringLiteral("ADD GAME"), is_active ? l.ink : l.muted);
            p.restore();
            shelf_hits.append({box.adjusted(-2, -14, 2, 4), 1, i});
        }
        p.restore(); // slot_vis
    }

    // 0.25s Lightly Breathing Translucent Metadata Popup placed in the blank space above the
    // spines so it never covers spine art, auto-sized so titles never truncate.
    if (!neo_side && neo_pop_alpha > 0.008 && neo_active >= 0 && neo_active < count && !shelf_stage && !neo_hide_flying) {
        const ShelfTitle& st = titles[neo_active];
        const Game& game = st.game;
        const TrackerTitle* tr = TrackerOf(game.id);
        const qint64 read = tr != nullptr ? tr->read : game.chars;
        const qint64 spent = tr != nullptr && tr->hours > 0 ? static_cast<qint64>(tr->hours * 3.6e6) : game.active_ms;
        const int pct = tr != nullptr && tr->total > 0 ? std::clamp(static_cast<int>(std::lround(100.0 * read / tr->total)), 0, 100) : -1;
        const TitleRecord rec = RecordOf(game.id);

        const QString said = ShelfTitleOf(game.id, game.title);
        const bool jp = HasJapanese(said);
        const QString disp_title = jp ? said : said.toUpper();
        const QFont tface = jp ? ShelfFont(l.text, 17.5) : ShelfFont(l.display, 15.5, 0.03);
        const bool has_sub = !jp && HasJapanese(game.title);
        const QString sub_text = has_sub ? ShelfName(game.title) : QString();
        const QFont sub_face = ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 11.0);

        const QFontMetricsF tfm(tface);
        const QFontMetricsF sfm(sub_face);
        const double want_w = std::max(tfm.horizontalAdvance(disp_title), has_sub ? sfm.horizontalAdvance(sub_text) : 0.0) + 44.0;
        const double pw = std::clamp(want_w, 380.0, std::min(640.0, view_w - 24.0));
        const double iw = pw - 36.0;
        const QRectF title_rect_m = tfm.boundingRect(QRectF(0, 0, iw, 240), Qt::TextWordWrap | Qt::AlignLeft, disp_title);
        const double title_h = std::max(22.0, title_rect_m.height());
        const double sub_h = has_sub ? std::max(16.0, sfm.boundingRect(QRectF(0, 0, iw, 140), Qt::TextWordWrap | Qt::AlignLeft, sub_text).height()) + 2.0 : 0.0;
        const double ph = 28.0 + title_h + sub_h + 56.0;

        const double band_top = 74.0;
        const double band_bottom = floor_y - max_case_h - 14.0; // clean headroom above the tallest spine
        const double breathe_dy = std::sin(neo_breathe) * 3.0 * neo_pop_alpha;
        const double enter_dy = (1.0 - neo_pop_alpha) * -6.0;
        const double px = ShelfLeft + (view_w - pw) * 0.5;
        const double py = std::clamp(band_top + (band_bottom - band_top - ph) * 0.5, band_top, std::max(band_top, band_bottom - ph)) + breathe_dy + enter_dy;
        const QRectF card(px, py, pw, ph);

        p.save();
        p.setOpacity(p.opacity() * neo_pop_alpha);
        // Subtle drop shadow + frosted glass body.
        p.setPen(Qt::NoPen);
        p.setBrush(QColor(0, 0, 0, light_ground ? 28 : 88));
        p.drawRoundedRect(card.adjusted(0, 5, 0, 9), 8.0, 8.0);

        QColor glass = l.raised;
        glass.setAlphaF(overlay_blur ? 0.88 : 0.96);
        p.setBrush(glass);
        p.setPen(QPen(Faded(l.rule, 0.95), 1.0));
        p.drawRoundedRect(card, 7.0, 7.0);

        const double ix = card.left() + 18.0;
        const QString sys = SystemShown(game, st.system).toUpper();
        const double id_end = ix + Put(p, tiny, ix, card.top() + 20.0, QStringLiteral("%1 · %2").arg(sys, game.id.toUpper()), l.muted);
        const double read_end = PutReadBy(p, tiny, id_end + 12, card.top() + 20.0, HowRead(game), ReadColour(HowRead(game)), l.muted, false);
        if (ResumeSaved(game) > 0) {
            PutResumeMark(p, tiny, read_end + 6, card.top() + 20.0, l.ink);
        }
        if (rec.figures.Known()) {
            const QString jtxt = QStringLiteral("JITEN %1/5").arg(Home::Jiten::BadgeText(rec.figures.difficulty).toUpper());
            Put(p, tiny, card.right() - 18.0, card.top() + 20.0, jtxt, SmallAccent(ColoursOf(l)), 1);
        }

        double cur_y = card.top() + 28.0;
        p.setFont(tface);
        p.setPen(l.ink);
        p.drawText(QRectF(ix, cur_y, iw, title_h + 6.0), Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, disp_title);
        cur_y += title_h + 2.0;
        if (has_sub) {
            p.setFont(sub_face);
            p.setPen(l.muted);
            p.drawText(QRectF(ix, cur_y, iw, sub_h + 4.0), Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, sub_text);
            cur_y += sub_h;
        }

        // Progress hairline.
        const QRectF bar(ix, cur_y + 8.0, iw, 2.5);
        p.fillRect(bar, Faded(l.rule, 0.75));
        const double fill = pct >= 0 ? pct / 100.0 : (read > 0 ? std::clamp(read / 250000.0, 0.06, 1.0) : 0.0);
        if (fill > 0.0) {
            p.fillRect(QRectF(bar.left(), bar.top(), bar.width() * fill, bar.height()), l.accent);
        }

        const QString stats = IsMissing(game) ? ReadSaid(game) : ReadingMode() ? QStringLiteral("%1 CH · %2").arg(CountText(read), PlayClock(spent)) : PlayedText(spent, game.last_day);
        Put(p, mono, ix, bar.bottom() + 18.0, stats, l.ink);
        Put(p, tiny, card.right() - 18.0, bar.bottom() + 18.0,
            pct >= 0 ? QStringLiteral("%1% · ENTER TO OPEN").arg(pct) : QStringLiteral("ENTER TO OPEN"), l.muted, 1);
        p.restore();
        neo_sway_area = card.adjusted(-6, -10, 6, 16);
        if (neo_pop_alpha > 0.4) {
            shelf_hits.append({card, 29, neo_active});
        }
    }

    p.restore(); // shelf viewport clip
    if (neo_side) {
        PaintShelfNeoPanel(p, QRectF(ShelfLeft + half + 28.0, 96.0, shelf_right - 12.0 - (ShelfLeft + half + 28.0), ShelfBottom - 96.0));
    }

    // Console floor rail on the right (exact match to Spine Shelf).
    const QFont floor_font = FloorFont(l.display);
    const double floor_left = ShelfRight - FloorColumn + 18;
    for (int i = 0; i <= sections.size(); ++i) {
        const double y = ShelfTop + 10 + i * FloorStep(sections.size());
        const bool here = i == shelf_section;
        const QString name = i == 0 ? QStringLiteral("ALL") : SystemLabel(library, sections[i - 1]).toUpper();
        const QString fit_name = Paint::Fit(name, floor_font, FloorColumn - 42);
        if (here) {
            PutHalo(p, floor_font, ShelfRight - 4, y + 22, fit_name, l.ink, l.accent, dots_time, light_ground, 1);
        } else {
            Put(p, floor_font, ShelfRight - 4, y + 22, fit_name, ShelfHovered(10, i) ? l.ink : Faded(l.muted, 0.72), 1);
        }
        Put(p, tiny, floor_left, y + 22, QString::number(SectionGames(i).size()), Faded(here ? l.ink : l.muted, 0.65));
        shelf_hits.append({QRectF(floor_left - 8, y, ShelfRight - floor_left + 8, FloorStep(sections.size()) - 2), 10, i});
    }

    p.restore(); // tab_body_dx

    // Footer (exact match to Spine Shelf).
    p.fillRect(QRectF(ShelfLeft, 646, ShelfRight - ShelfLeft, 1), l.rule);
    if (!notice.isEmpty()) {
        const QFont say = ShelfFont(l.text, 14);
        Put(p, say, SheetW / 2, 676, Paint::Fit(notice, say, ShelfRight - ShelfLeft), l.ink, 2);
        return;
    }
    if (shelf_sorting) {
        PaintSortLine(p, 674);
        return;
    }
    PutKeys(p, tiny, ShelfRight, 674,
            WithMusic({{QStringLiteral("↑"), Qt::Key_Up}, {QStringLiteral("↓ CONSOLE"), Qt::Key_Down}, {QStringLiteral("←"), Qt::Key_Left},
             {QStringLiteral("→ PEEK"), Qt::Key_Right}, {QStringLiteral("ENTER OPEN"), Qt::Key_Return}, {QStringLiteral("Q / E TAB"), Qt::Key_E},
             {QStringLiteral("ESC QUIT"), Qt::Key_Escape}}));
}

QString HomeWindow::ConsoleKeyOfGame(const QString& id) const {
    for (auto it = console_games.cbegin(); it != console_games.cend(); ++it) {
        for (const ConsoleGame& one : it.value()) {
            if (one.id == id) {
                return it.key();
            }
        }
    }
    return {};
}

void HomeWindow::PaintShelfNeoPanel(QPainter& p, const QRectF& area) {
    // Shelf Neo with few games: the game in hand beside the shelf, as its game page has it but
    // shorter: the box, what it is, what was read, the way in and its summary.
    const ShelfLook& l = *shelf_look;
    const QList<ShelfTitle>& titles = ShelfTitles();
    const int count = static_cast<int>(titles.size());
    const int idx = neo_active >= 0 ? neo_active : shelf_choice;
    const QFont tiny = ShelfFont(l.mono, 9.5, 0.14);
    const QFont mono = ShelfFont(l.mono, 11.5, 0.06);
    const QFont key_face = ShelfFont(l.display, 11, 0.16);
    const double left = area.left();
    const double width = area.width();
    const double device = p.worldTransform().m11() * (p.device() != nullptr ? p.device()->devicePixelRatioF() : 1.0);

    if (idx < 0 || idx >= count) {
        const QFont face = ShelfFont(l.text, 18);
        const double mid = area.top() + area.height() * 0.42;
        Put(p, face, left, mid, Paint::Fit(QStringLiteral("A game from a file, a window or a texthooker"), face, width), l.ink);
        const QRectF key(left, mid + 26, 200, 44);
        p.fillRect(key, ShelfHovered(1, count) ? Faded(l.accent, 0.84) : l.accent);
        Put(p, key_face, key.center().x(), key.center().y() + 4.0, QStringLiteral("ADD GAME"), Qt::white, 2);
        shelf_hits.append({key, 1, count});
        return;
    }

    const ShelfTitle& title = titles[idx];
    const Game& game = title.game;
    const TitleRecord record = RecordOf(game.id);
    const TrackerTitle* tracked = TrackerOf(game.id);
    const qint64 read = tracked != nullptr ? tracked->read : game.chars;
    const qint64 spent = tracked != nullptr && tracked->hours > 0 ? static_cast<qint64>(tracked->hours * 3.6e6) : game.active_ms;
    const QString day = tracked != nullptr ? std::max(tracked->last, game.last_day) : game.last_day;
    const int pct = tracked != nullptr && tracked->total > 0 ? std::clamp(static_cast<int>(std::lround(100.0 * read / tracked->total)), 0, 100) : -1;

    // The text column's height beside the box, worked out first so that the whole panel can
    // stand in the middle of the shelf's height.
    const QString said = ShelfTitleOf(game.id, game.title);
    const bool jp = HasJapanese(said);
    const QFont tface = jp ? ShelfFont(l.text, 22) : ShelfFont(l.display, 19, 0.03);
    const QString shown_title = jp ? said : said.toUpper();
    const QFontMetricsF tfm(tface);
    const double th = std::min(tfm.boundingRect(QRectF(0, 0, std::max(80.0, width - 200.0), 400), Qt::TextWordWrap | Qt::AlignLeft, shown_title).height(),
                               tfm.lineSpacing() * 3.0);
    const bool has_own = !jp && HasJapanese(game.title);
    const bool has_jiten = record.figures.Known();
    const bool has_figures = read > 0 || spent > 0;
    const double column_h = 10.0 + 10.0 + th + 6.0 + (has_own ? 14.0 : 0.0) + (has_jiten ? 24.0 : 0.0) + (has_figures ? 22.0 : 0.0) +
                            (!day.isEmpty() || IsMissing(game) ? 22.0 : 0.0);
    const ShownSummary shown_summary = SummaryOf(record);
    const QFont about = ShelfFont(l.text, 14);
    const QFont link = ShelfFont(l.mono, 11, 0.14);
    const double line_h = 22.0;
    QStringList lines;
    for (const QString& paragraph : shown_summary.text.split(QStringLiteral("\n\n"), Qt::SkipEmptyParts)) {
        if (!lines.isEmpty()) {
            lines.append(QString());
        }
        if (HasJapanese(paragraph)) {
            QTextLayout layout(paragraph.simplified(), about);
            QTextOption option;
            option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
            layout.setTextOption(option);
            layout.beginLayout();
            for (QTextLine line = layout.createLine(); line.isValid(); line = layout.createLine()) {
                line.setLineWidth(width);
                lines.append(layout.text().mid(line.textStart(), line.textLength()));
            }
            layout.endLayout();
        } else {
            lines.append(Wrap(paragraph.simplified(), about, width, 100000));
        }
    }
    const double head_h = std::max(236.0, column_h) + 14.0;
    const double keys_h = 24.0 + 18.0 + 44.0;
    const double summary_h = lines.isEmpty() ? 0.0 : 34.0 + std::min(static_cast<double>(lines.size()) * 22.0, area.height()) + 24.0;
    const double content_h = std::min(area.height(), head_h + keys_h + summary_h);
    // Higher where the keys under the play key would run past the panel's foot.
    const QList<GameKey> keys = GameKeys(width, game, false);
    const double rows_h = keys.isEmpty() ? 0.0 : 10.0 + keys.last().box.bottom();
    const double top = std::min(area.top() + std::round((area.height() - content_h) * 0.45), std::max(area.top(), area.bottom() - head_h - keys_h - rows_h));

    // The box, at the left, at most 236 high and 178 wide.
    const QPixmap raw_cover = TitleCover(game);
    const double aspect = !raw_cover.isNull() ? static_cast<double>(raw_cover.width()) / std::max(1, raw_cover.height()) : 0.71;
    double ch = 236.0;
    double cw = ch * std::clamp(aspect, 0.56, 1.4);
    if (cw > 178.0) {
        cw = 178.0;
        ch = cw / std::clamp(aspect, 0.56, 1.4);
    }
    const QRectF cover(left, top + 14.0, std::round(cw), std::round(ch));
    p.save();
    p.setPen(Qt::NoPen);
    p.setBrush(QColor(0, 0, 0, l.ground.lightness() > 140 ? 30 : 90));
    p.drawRoundedRect(cover.adjusted(2, 8, 2, 12), 4.0, 4.0);
    QPainterPath clip;
    clip.addRoundedRect(cover, 3.0, 3.0);
    p.setClipPath(clip, Qt::IntersectClip);
    p.setOpacity(p.opacity() * BoxAlpha(game, 1));
    if (!raw_cover.isNull()) {
        const QPair<QPixmap, QPixmap> cov = FlowCover(game, cover.size() * device);
        if (!cov.first.isNull()) {
            p.drawPixmap(cover, cov.first, QRectF(cov.first.rect()));
        }
    } else {
        QColor tint;
        CaseSpine(game, 8, &tint);
        p.fillRect(cover, tint.isValid() ? tint : l.raised);
    }
    p.restore();
    PaintBoxArtKey(p, cover, game);

    // What it is, beside the box.
    const double tx = cover.right() + 22.0;
    const double tw = area.right() - tx;
    double y = cover.top() + 10.0;
    const QString console = SystemShown(game, title.system).toUpper();
    const double id_end = tx + Put(p, tiny, tx, y, Paint::Fit(QStringLiteral("%1 · %2").arg(console, game.id.toUpper()), tiny, tw - 30), l.muted);
    PutReadBy(p, tiny, id_end + 10, y, HowRead(game), ReadColour(HowRead(game)), l.muted, false);
    const double title_h = std::min(tfm.boundingRect(QRectF(0, 0, tw, 400), Qt::TextWordWrap | Qt::AlignLeft, shown_title).height(),
                                    tfm.lineSpacing() * 3.0);
    p.save();
    p.setFont(tface);
    p.setPen(l.ink);
    p.drawText(QRectF(tx, y + 10.0, tw, title_h + 2.0), Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, shown_title);
    p.restore();
    y += 10.0 + title_h + 6.0;
    if (has_own) {
        const QFont own = ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 12.5);
        y += 14.0;
        Put(p, own, tx, y, Paint::Fit(ShelfName(game.title), own, tw), l.muted);
    }
    y += 26.0;
    if (has_jiten) {
        PutJiten(p, tiny, tx, y, record.figures, l.muted, tw);
        y += 24.0;
    }
    if (has_figures) {
        QStringList figures;
        if (ReadingMode()) {
            figures.append(pct >= 0 ? QStringLiteral("%1 CH · %2%").arg(CountText(read)).arg(pct) : QStringLiteral("%1 CH").arg(CountText(read)));
        }
        if (spent > 0) {
            figures.append(PlayClock(spent));
        }
        Put(p, mono, tx, y, Paint::Fit(figures.join(QStringLiteral(" · ")), mono, tw), l.ink);
        y += 22.0;
    }
    if (IsMissing(game)) {
        Put(p, tiny, tx, y, ReadSaid(game), l.muted);
    } else if (!day.isEmpty()) {
        Put(p, tiny, tx, y, Paint::Fit(LastWord() + DayText(day, true).toUpper(), tiny, tw), l.muted);
    }
    if (const qint64 resume = ResumeSaved(game); resume > 0) {
        y += day.isEmpty() ? 0.0 : 20.0;
        PutResumeLine(p, tiny, tx, y, resume, l.ink, l.muted, tw);
    }

    // How far, and the way in.
    double by = std::max(cover.bottom(), y) + 24.0;
    const QRectF bar(left, by, width, 3.0);
    p.fillRect(bar, Faded(l.rule, 0.75));
    const double fill = pct >= 0 ? pct / 100.0 : 0.0;
    if (fill > 0.0) {
        p.fillRect(QRectF(bar.left(), bar.top(), bar.width() * fill, bar.height()), l.accent);
    }
    by += 18.0;
    const QRectF go(left, by, 200, 44);
    p.fillRect(go, ShelfHovered(3, 0) ? Faded(l.accent, 0.84) : l.accent);
    Put(p, key_face, go.center().x(), go.center().y() + 4.0, KeyWord(game, read), KeyInk(l.accent, l.ground), 2);
    shelf_hits.append({go, 3, 0});
    const double keys_bottom = PaintGameKeys(p, left, go.bottom() + 10.0, left + width, idx, game, true, false);

    // What the game is about: as many lines as there is room for, and MORE for the game page.
    if (lines.isEmpty()) {
        return;
    }
    double ty = keys_bottom + 34.0;
    const double last = area.bottom() - line_h - 4.0;  // a line kept for the credit and MORE
    bool cut = false;
    for (int i = 0; i < lines.size(); ++i) {
        const double step = lines[i].isEmpty() ? line_h * 0.5 : line_h;
        if (ty > last) {
            cut = true;
            break;
        }
        if (lines[i].isEmpty()) {
            ty += step;
            continue;
        }
        QString shown = lines[i];
        const bool next_fits = ty + line_h <= last;
        if (!next_fits && i + 1 < lines.size()) {
            shown = QFontMetricsF(about).elidedText(shown + QStringLiteral(" …"), Qt::ElideRight, width);
            cut = true;
            Put(p, about, left, ty, shown, Faded(l.ink, 0.86));
            ty += step;
            break;
        }
        Put(p, about, left, ty, shown, Faded(l.ink, 0.86));
        ty += step;
    }
    if (!shown_summary.credit.isEmpty()) {
        Put(p, link, area.right(), ty + 2.0, shown_summary.credit, l.muted, 1);
    }
    if (cut) {
        const double w = QFontMetricsF(link).horizontalAdvance(QStringLiteral("MORE"));
        Put(p, link, left, ty + 2.0, QStringLiteral("MORE"), ShelfHovered(29, idx) ? l.ink : SmallAccent(ColoursOf(l)));
        shelf_hits.append({QRectF(left - 6, ty - 16, w + 12, 26), 29, idx});
    }
}

void HomeWindow::PaintLibraryStageNeo(QPainter& p) {
    const ShelfLook& l = *shelf_look;
    const bool light_ground = l.ground.lightness() > 140;
    const QList<ShelfTitle>& titles = ShelfTitles();
    const int count = static_cast<int>(titles.size());
    const int total = count + AddSpine();
    const QStringList sections = ShelfSections();
    const QFont small = ShelfFont(l.mono, 11, 0.14);
    const QFont tiny = ShelfFont(l.mono, 9.5, 0.14);
    const QFont mono = ShelfFont(l.mono, 11.5, 0.08);
    const QFont row_face = ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 14.5);
    const QFont key_face = ShelfFont(l.display, 11, 0.16);
    const double w_all = ShelfRight - ShelfLeft;
    const double device = p.worldTransform().m11() * (p.device() != nullptr ? p.device()->devicePixelRatioF() : 1.0);

    p.save();
    p.translate(tab_body_dx, 0);

    // ---- Console navigation header (y = 65..129, matching Case Stage) ----
    const int section_count = static_cast<int>(sections.size()) + 1;
    {
        auto short_name = [&](int sec) {
            return sec == 0 ? QStringLiteral("ALL") : SystemLabel(library, sections.value(sec - 1)).toUpper();
        };
        const double cx = (ShelfLeft + ShelfRight) * 0.5;
        const QFont nav_face = ShelfFont(l.display, 12.5, 0.14);
        const QFont arrow_face = ShelfFont(l.mono, 11, 0.0);
        const QFont head_face = ShelfFont(l.display, 22, 0.14);

        if (section_count > 1) {
            const int prev_sec = (shelf_section + section_count - 1) % section_count;
            const int next_sec = (shelf_section + 1) % section_count;
            const bool prev_hot = ShelfHovered(11, Qt::Key_Left);
            const QRectF prev_pill(ShelfLeft, 86, 26, 18);
            p.save();
            p.setPen(Qt::NoPen);
            p.setBrush(prev_hot ? l.accent : l.ink);
            p.drawRoundedRect(prev_pill, 9, 9);
            p.restore();
            Put(p, arrow_face, prev_pill.center().x(), prev_pill.center().y() + 4.0, QStringLiteral("←"), l.ground, 2);
            const double pw = Put(p, nav_face, ShelfLeft + 34, 99, short_name(prev_sec), prev_hot ? l.ink : l.muted);
            shelf_hits.append({QRectF(ShelfLeft - 4, 74, 34 + pw + 14, 42), 11, Qt::Key_Left});

            const bool next_hot = ShelfHovered(11, Qt::Key_Right);
            const QRectF next_pill(ShelfRight - 26, 86, 26, 18);
            p.save();
            p.setPen(Qt::NoPen);
            p.setBrush(next_hot ? l.accent : l.ink);
            p.drawRoundedRect(next_pill, 9, 9);
            p.restore();
            Put(p, arrow_face, next_pill.center().x(), next_pill.center().y() + 4.0, QStringLiteral("→"), l.ground, 2);
            const double nw = Put(p, nav_face, ShelfRight - 34, 99, short_name(next_sec), next_hot ? l.ink : l.muted, 1);
            shelf_hits.append({QRectF(ShelfRight - 34 - nw - 10, 74, 34 + nw + 14, 42), 11, Qt::Key_Right});
        }
        const QString cur_short = short_name(shelf_section);
        const QString cur_full = shelf_section == 0 ? QStringLiteral("ALL CONSOLES") : sections.value(shelf_section - 1).toUpper();
        const int owned = ShelfOwned();
        const QString cur_sub = QStringLiteral("%1 · %2 %3").arg(cur_full).arg(owned).arg(owned == 1 ? QStringLiteral("GAME") : QStringLiteral("GAMES"));
        PutHalo(p, head_face, cx, 95, cur_short, l.ink, l.accent, dots_time, light_ground, 2);
        Put(p, tiny, cx, 111, cur_sub, l.muted, 2);
        if (section_count > 1) {
            const double pip_w = section_count > 12 ? 12.0 : 18.0;
            const double pip_gap = 5.0;
            const double total_w = section_count * pip_w + (section_count - 1) * pip_gap;
            const double start_x = cx - total_w * 0.5;
            for (int i = 0; i < section_count; ++i) {
                const double px = start_x + i * (pip_w + pip_gap);
                p.fillRect(QRectF(px, 119, pip_w, 3), i == shelf_section ? l.accent : (ShelfHovered(10, i) ? l.ink : Faded(l.rule, 0.9)));
                shelf_hits.append({QRectF(px - 2, 113, pip_w + 4, 15), 10, i});
            }
        }
        p.fillRect(QRectF(ShelfLeft, 129, w_all, 1), l.rule);
    }

    // ---- Breathing 3D molded hero case + true 3D reflection + inward corner ticks (y = 136..322) ----
    if (shelf_choice < count) {
        const ShelfTitle& title = titles[shelf_choice];
        const Game& game = title.game;
        const NeoCaseMetrics cm = NeoMetricsFor(title.system);
        const QPixmap raw_cover = TitleCover(game);
        const double aspect = !raw_cover.isNull() ? static_cast<double>(raw_cover.width()) / std::max(1, raw_cover.height()) : 0.71;
        double bh = 166.0;
        double bw = bh * std::clamp(aspect, 0.56, 1.12);
        if (bw > 152.0) {
            bw = 152.0;
            bh = bw / std::clamp(aspect, 0.56, 1.12);
        }
        QColor tint;
        CaseSpine(game, 8, &tint);
        const QPair<QPixmap, QPixmap> cov = FlowCover(game, QSizeF(bw, bh) * device * 1.15);
        const double depth = std::clamp(cm.depth * 0.78, 11.0, 20.0);
        const QPixmap sp = FlowSpine(game, QSizeF(depth, bh) * device * 1.15);
        const QPixmap sp_r = NeoSpineRefl(game, QSizeF(depth, bh) * device * 1.15);

        const double by = std::sin(neo_breathe) * 3.4;
        const double byaw = std::cos(neo_breathe * 0.7) * 2.0;
        const bool stage_active = shelf_stage || neo_stage_p > 0.002;
        double hero_vis = 1.0;
        if (neo_hide_flying) {
            hero_vis = 0.0;
        } else if (stage_active) {
            hero_vis = 1.0 - std::clamp(neo_stage_p / 0.14, 0.0, 1.0);
        } else {
            neo_origin_center = QPointF(ShelfLeft + 92.0, 224.0 + by);
            neo_origin_h = bh;
            neo_origin_yaw = 13.5 + byaw;
        }
        if (hero_vis > 0.004) {
            p.save();
            hero_vis *= BoxAlpha(game, 1);
            if (hero_vis < 0.999) {
                p.setOpacity(p.opacity() * hero_vis);
            }
            NeoBoxParams bp;
            bp.center = QPointF(ShelfLeft + 92.0, 224.0);
            bp.width = bw;
            bp.height = bh;
            bp.depth = depth;
            bp.yaw_deg = 13.5 + byaw;
            bp.pitch_deg = 2.4;
            bp.breathe_y = by;
            bp.bob = 3.4;
            bp.corner = cm.corner * 0.85;
            bp.refl_alpha = light_ground ? 0.22 : 0.34;
            bp.light_ground = light_ground;
            bp.body = tint.isValid() ? tint : cm.plastic;
            bp.accent = l.accent;
            bp.ground = l.ground;
            bp.cover = cov.first;
            bp.cover_refl = cov.second;
            bp.spine = sp;
            bp.spine_refl = sp_r;
            const QRectF hero_bounds = PaintNeoBox3D(p, bp);
            neo_sway_area = NeoSwayOf(hero_bounds);
            const double hero_pull = neo_stage_rows.value(shelf_choice).pull;
            PaintNeoCornerTicks(p, hero_bounds, l.accent, std::clamp(0.35 + 0.65 * hero_pull, 0.0, 1.0), 7.5, 22.0);
            shelf_hits.append({hero_bounds.adjusted(-8, -8, 8, 8), 1, shelf_choice});
            p.restore();
        }

        // Metadata column beside the 3D hero case.
        const QString console = SystemShown(game, title.system).toUpper();
        const double ix = ShelfLeft + 198.0;
        const double iw = ShelfRight - 224.0 - ix - 16.0;
        const TrackerTitle* tracked = TrackerOf(game.id);
        const qint64 read = tracked != nullptr ? tracked->read : game.chars;
        const qint64 spent = tracked != nullptr && tracked->hours > 0 ? static_cast<qint64>(tracked->hours * 3.6e6) : game.active_ms;
        const QString day = tracked != nullptr ? std::max(tracked->last, game.last_day) : game.last_day;
        const int pct = tracked != nullptr && tracked->total > 0 ? std::clamp(static_cast<int>(std::lround(100.0 * read / tracked->total)), 0, 100) : -1;

        Put(p, tiny, ix, 152, QStringLiteral("%1 · %2").arg(console, game.id.toUpper()), l.muted);
        const QString said = ShelfTitleOf(game.id, game.title);
        const bool jp = HasJapanese(said);
        const QFont tface = jp ? ShelfFont(l.text, 26) : ShelfFont(l.display, 24, 0.03);
        PutHalo(p, tface, ix, 190, Paint::Fit(jp ? said : said.toUpper(), tface, iw), l.ink, l.accent, dots_time, light_ground);
        if (!jp && HasJapanese(game.title)) {
            const QFont sub = ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 12.5);
            Put(p, sub, ix, 212, Paint::Fit(ShelfName(game.title), sub, iw), l.muted);
        }
        const double jiten_end = PutJiten(p, tiny, ix, 229, RecordOf(game.id).figures, l.muted, iw);
        {
            const double at = jiten_end > ix ? jiten_end + 16 : ix;
            const double read_end = PutReadBy(p, tiny, at, 229, HowRead(game), ReadColour(HowRead(game)), l.muted, true, iw - (at - ix), false,
                                              ReadSaid(game));
            if (ResumeSaved(game) > 0 && read_end + 16 < ix + iw) {
                PutResumeMark(p, tiny, read_end + 10, 229, l.ink);
            }
        }
        const QString meta = IsMissing(game) ? QString() : !ReadingMode() ? PlayedText(spent, day) : QStringLiteral("%1 CH%2 · %3 · LAST %4")
                                 .arg(CountText(read), pct >= 0 ? QStringLiteral(" (%1%)").arg(pct) : QString(), PlayClock(spent),
                                      day.isEmpty() ? QStringLiteral("—") : DayText(day, true).toUpper());
        Put(p, mono, ix, 247, Paint::Fit(meta, mono, iw), l.ink);
        const int dots_n = 28;
        const int lit_dots = pct >= 0 ? std::clamp(pct * dots_n / 100, 0, dots_n)
                                      : (read > 0 ? std::clamp(static_cast<int>(std::min<qint64>(read / 10000 + 1, dots_n)), 1, dots_n) : 0);
        p.save();
        p.setPen(Qt::NoPen);
        for (int d = 0; d < (ReadingMode() && !IsMissing(game) ? dots_n : 0); ++d) {
            p.setBrush(d < lit_dots ? (d >= std::max(0, lit_dots - 4) ? l.accent : l.ink) : Faded(l.muted, 0.26));
            p.drawEllipse(QPointF(ix + 3 + d * 11.0, 269), 2.8, 2.8);
        }
        p.restore();
        const TitleReading& reading = ReadingOf(game.id);
        if (!reading.lines.isEmpty()) {
            const QFont jp_face = ShelfFont(QStringLiteral("ZenKakuGothicNew-Medium.ttf"), 12.5);
            Put(p, jp_face, ix, 301, Paint::Fit(reading.LastRead().text, jp_face, iw), Faded(l.ink, 0.72));
        }
        const QRectF ckey(ShelfRight - 210, 178, 210, 40);
        p.fillRect(ckey, ShelfHovered(3, 0) ? Faded(l.accent, 0.84) : l.accent);
        shelf_hits.append({ckey, 3, 0});
        Put(p, key_face, ckey.center().x(), ckey.center().y() + 4.0, KeyWord(game, read), KeyInk(l.accent, l.ground), 2);
        if (reading.line_count > 0) {
            const QRectF bkey(ShelfRight - 210, 228, 210, 38);
            p.setPen(QPen(ShelfHovered(24, 0) ? l.ink : l.rule, 1));
            p.setBrush(Qt::NoBrush);
            p.drawRect(bkey.adjusted(0.5, 0.5, -0.5, -0.5));
            shelf_hits.append({bkey, 24, 0});
            Put(p, key_face, bkey.center().x(), bkey.center().y() + 4.0, QStringLiteral("BACKLOG"), l.ink, 2);
        }
    } else {
        PutHalo(p, ShelfFont(l.display, 26, 0.03), ShelfLeft, 196, QStringLiteral("ADD GAME"), l.ink, l.accent, dots_time, light_ground);
        Put(p, mono, ShelfLeft, 228, QStringLiteral("Press Enter to add a game from file, window, or texthooker"), l.muted);
    }
    p.fillRect(QRectF(ShelfLeft, 326, w_all, 1), l.rule);

    // ---- Stacked horizontal spines with independent monotonic cubic pull-out waves ----
    const int shown = 7;
    const double row_h = 42.0, top_y = 334.0;
    const double list_top = neo_list_pos;
    p.save();
    p.setClipRect(QRectF(ShelfLeft - 16, 328, w_all + 32, shown * row_h + 6), Qt::IntersectClip);

    const double case_h = 28.0;
    const int from = std::max(0, static_cast<int>(std::floor(list_top)) - 1);
    const int to = std::min(total - 1, static_cast<int>(std::ceil(list_top)) + shown);
    for (int idx = from; idx <= to; ++idx) {
        const double slot = idx - list_top;
        const bool on = idx == shelf_choice;
        const double alpha = std::clamp(1.0 + slot, 0.0, 1.0) * std::clamp(shown - slot, 0.0, 1.0);
        if (alpha <= 0.01) {
            continue;
        }
        const double ry = top_y + slot * row_h;
        if (!InClip(p, QRectF(ShelfLeft, ry - 8, w_all, row_h + 16))) {
            if (slot > -0.5 && slot < shown - 0.5) {
                shelf_hits.append({QRectF(ShelfLeft, ry, w_all, row_h), 1, idx});
            }
            continue;
        }
        const double yc = ry + row_h * 0.5;
        const double row_pull = neo_stage_rows.value(idx).pull;
        const double hover = spine_lift.value(idx, 0);
        const double pull_dx = 28.0 * row_pull + 8.0 * hover;

        p.save();
        p.setOpacity(p.opacity() * alpha);
        if (row_pull > 0.01) {
            QLinearGradient wash(ShelfLeft, 0, ShelfRight, 0);
            wash.setColorAt(0.0, Faded(l.accent, 0.14 * row_pull));
            wash.setColorAt(0.65, Faded(l.accent, 0.04 * row_pull));
            wash.setColorAt(1.0, Faded(l.accent, 0.0));
            p.fillRect(QRectF(ShelfLeft, ry, w_all, row_h), wash);
        }

        const double x0 = ShelfLeft + 92.0 + pull_dx;
        const double sh = case_h - 4.0 + 4.0 * row_pull;
        if (idx < count) {
            const ShelfTitle& t = titles[idx];
            const Game& g = t.game;
            const QFont sys_face = ShelfFont(l.display, 9.5, 0.08);
            Put(p, sys_face, ShelfLeft + 10, ry + 19, Paint::Fit(SystemLabel(library, t.system).toUpper(), sys_face, 78), on ? l.ink : l.muted);
            const ReadBy how = HowRead(g);
            const double read_end = PutReadBy(p, sys_face, ShelfLeft + 10, ry + 33, how, ReadColour(how), l.muted, false);
            if (ResumeSaved(g) > 0) {
                PutResumeMark(p, sys_face, read_end + 6, ry + 33, on ? l.ink : l.muted);
            }
            QColor tint;
            const QPixmap laid = CaseSpine(g, case_h * device, &tint);
            double len = 260.0;
            p.save();
            p.setOpacity(p.opacity() * BoxAlpha(g, row_pull));
            if (!laid.isNull()) {
                len = std::min(340.0, sh * laid.width() / std::max(1, laid.height()));
                const QRectF face(x0, yc - sh * 0.5, len, sh);
                const QColor body = tint.isValid() ? tint : l.raised;
                const double depth = 2.5 + 3.5 * row_pull;
                p.setPen(Qt::NoPen);
                p.setBrush(body.lighter(light_ground ? 112 : 132));
                p.drawPolygon(QPolygonF({face.topLeft(), face.topRight(), face.topRight() + QPointF(depth * 0.8, -depth),
                                         face.topLeft() + QPointF(depth * 0.8, -depth)}));
                p.setBrush(body.darker(150));
                p.drawPolygon(QPolygonF({face.topRight(), face.topRight() + QPointF(depth * 0.8, -depth),
                                         face.bottomRight() + QPointF(depth * 0.8, -depth), face.bottomRight()}));
                p.save();
                QPainterPath fclip;
                fclip.addRoundedRect(face, 2.5, 2.5);
                p.setClipPath(fclip, Qt::IntersectClip);
                p.drawPixmap(face, laid, QRectF(laid.rect()));
                p.restore();
                len += depth;
            } else {
                const QRectF pill(x0, yc - sh * 0.5, len, sh);
                p.fillRect(pill, Faded(l.raised, 0.65));
            }
            p.restore();
            const double lx = x0 + len + 16.0;
            const double room = ShelfRight - 360.0 - lx;
            if (room > 50.0) {
                const QString label = Paint::Fit(ShelfTitleOf(g.id, g.title), row_face, room);
                if (on) {
                    PutHalo(p, row_face, lx, ry + 26, label, l.ink, l.accent, dots_time, light_ground);
                } else {
                    Put(p, row_face, lx, ry + 26, label, Faded(l.ink, 0.76));
                }
            }
            Put(p, tiny, ShelfRight - 250, ry + 25, g.id.toUpper(), l.muted, 1);
            const TrackerTitle* tr = TrackerOf(g.id);
            const qint64 ch = tr != nullptr ? tr->read : g.chars;
            const qint64 ms = tr != nullptr && tr->hours > 0 ? static_cast<qint64>(tr->hours * 3.6e6) : g.active_ms;
            const QString dy = tr != nullptr ? std::max(tr->last, g.last_day) : g.last_day;
            Put(p, mono, ShelfRight - 170, ry + 25, ch > 0 ? CountText(ch) + QStringLiteral(" CH") : ReadingMode() && !IsMissing(g) ? QStringLiteral("—") : QString(), on ? l.ink : l.muted, 1);
            Put(p, mono, ShelfRight - 6, ry + 25, IsMissing(g) ? ReadSaid(g) : dy.isEmpty() ? PlayClock(ms) : QStringLiteral("%1 · %2").arg(DayText(dy, true).toUpper(), PlayClock(ms)), l.muted, 1);
        } else {
            const QRectF ghost(x0, yc - sh * 0.5, 240, sh);
            p.setPen(QPen(on ? l.accent : Faded(l.rule, 0.9), 1, Qt::DashLine));
            p.setBrush(Qt::NoBrush);
            p.drawRoundedRect(ghost, 3.0, 3.0);
            Put(p, row_face, ghost.left() + 14, ry + 26, QStringLiteral("＋ ADD GAME"), on ? l.ink : l.muted);
        }
        p.fillRect(QRectF(ShelfLeft, ry + row_h - 1, w_all, 1), Faded(l.rule, 0.42));
        p.restore();
        if (slot > -0.5 && slot < shown - 0.5) {
            shelf_hits.append({QRectF(ShelfLeft, ry, w_all, row_h), 1, idx});
        }
    }
    p.restore(); // clip

    p.restore(); // tab_body_dx
    p.fillRect(QRectF(ShelfLeft, 646, w_all, 1), l.rule);
    if (PaintNotice(p)) {
        return;
    }
    PutKeys(p, tiny, ShelfRight, 674,
            WithMusic({{QStringLiteral("↑"), Qt::Key_Up}, {QStringLiteral("↓ GAME"), Qt::Key_Down}, {QStringLiteral("←"), Qt::Key_Left},
             {QStringLiteral("→ CONSOLE"), Qt::Key_Right}, {QStringLiteral("ENTER OPEN"), Qt::Key_Return}, {QStringLiteral("Q / E TAB"), Qt::Key_E},
             {QStringLiteral("ESC QUIT"), Qt::Key_Escape}}));
}

void HomeWindow::PaintLibraryFlowNeo(QPainter& p) {
    const ShelfLook& l = *shelf_look;
    const bool light_ground = l.ground.lightness() > 140;
    const QList<ShelfTitle>& titles = ShelfTitles();
    const int count = static_cast<int>(titles.size());
    const int total = count + AddSpine();
    const QStringList sections = ShelfSections();
    const QFont small = ShelfFont(l.mono, 11, 0.14);
    const QFont tiny = ShelfFont(l.mono, 9.5, 0.14);
    const QFont mono = ShelfFont(l.mono, 11.5, 0.08);
    const QFont key_face = ShelfFont(l.display, 11, 0.16);
    const double area_w = ShelfRight - FloorColumn - ShelfLeft;
    const double center_x = ShelfLeft + area_w * 0.5;
    const double floor_y = 474.0;
    const double device = p.worldTransform().m11() * (p.device() != nullptr ? p.device()->devicePixelRatioF() : 1.0);

    p.save();
    p.translate(tab_body_dx, 0);

    // ---- Wide elevated 3D orbital oval (capped at 16 visible titles, no drawn oval ring) ----
    const int ring_slots = std::min(std::max(total, 1), NeoFlowCap);
    const double rx = std::min(430.0, area_w * 0.43);
    const double elev = 138.0;
    const double max_arc = ring_slots * 0.5;
    const double pos = neo_flow_pos;
    const QRectF stage_area(ShelfLeft - 12, 70, area_w + 24, floor_y - 68);

    struct OrbItem {
        int idx{};
        double d{};
        double cos_t{};
        double sin_t{};
        double frontness{};
        double alpha{};
        bool is_front{};
    };
    QList<OrbItem> items;
    items.reserve(ring_slots + 2);
    for (int i = 0; i < total; ++i) {
        double d = std::fmod(i - pos, static_cast<double>(total));
        if (d > total * 0.5) {
            d -= total;
        }
        if (d < -total * 0.5) {
            d += total;
        }
        const double ad = std::fabs(d);
        if (total > NeoFlowCap && ad > max_arc + 0.15) {
            continue;
        }
        const double theta = total <= 1 ? 0.0 : d * (2.0 * NeoPi / ring_slots);
        const double sT = std::sin(theta);
        const double cT = std::cos(theta);
        const double frontness = (cT + 1.0) * 0.5;
        double alpha = 0.44 + 0.56 * std::pow(frontness, 0.72);
        if (total > NeoFlowCap && ad > max_arc - 0.85) {
            alpha *= std::clamp((max_arc + 0.1 - ad) / 0.95, 0.0, 1.0);
        }
        if (alpha <= 0.015) {
            continue;
        }
        items.append({i, d, cT, sT, frontness, alpha, ad < 0.35});
    }
    // Painter's algorithm back-to-front by cos(theta).
    std::sort(items.begin(), items.end(), [](const OrbItem& a, const OrbItem& b) {
        return a.cos_t < b.cos_t;
    });

    const auto paint_orb_card = [&](QPainter& q, const OrbItem& it, QList<Hit>& hits_out) {
        const double scale = 0.43 + 0.57 * std::pow(it.frontness, 0.90);
        const double base_h = 264.0;
        const double x = center_x + rx * it.sin_t;
        const double y_ring = -elev * (1.0 - it.cos_t) * 0.5;
        const double breathe = it.is_front ? std::sin(neo_breathe) * 4.2 : 0.0;
        const double yaw_drift = it.is_front ? (8.5 + std::cos(neo_breathe * 0.7) * 2.2) : 0.0;
        const double yaw = -it.sin_t * 50.0 + yaw_drift;

        if (it.idx < count) {
            const ShelfTitle& st = titles[it.idx];
            const Game& g = st.game;
            const NeoCaseMetrics cm = NeoMetricsFor(st.system);
            const QPixmap raw_cov = TitleCover(g);
            const double aspect = !raw_cov.isNull() ? static_cast<double>(raw_cov.width()) / std::max(1, raw_cov.height()) : 0.71;
            const double h = base_h * cm.height_scale;
            const double w = h * std::clamp(aspect, 0.56, 1.12);
            const double depth = cm.depth * 0.88;
            const bool fg = it.frontness > 0.35;
            const double mip = fg ? 1.10 : 0.55;
            const QPair<QPixmap, QPixmap> cov = FlowCover(g, QSizeF(w, h) * device * mip);
            QColor tint;
            CaseSpine(g, 8, &tint);
            const QPixmap sp = fg ? FlowSpine(g, QSizeF(depth, h) * device * mip) : QPixmap();
            const QPixmap sp_r = fg ? NeoSpineRefl(g, QSizeF(depth, h) * device * mip) : QPixmap();

            const double center_y = floor_y - 36.0 - h * 0.5 * scale + y_ring;
            const bool stage_active = shelf_stage || neo_stage_p > 0.002;
            double card_vis = 1.0;
            if (it.idx == shelf_choice && (neo_hide_flying || stage_active)) {
                if (neo_hide_flying) {
                    return;
                }
                card_vis = 1.0 - std::clamp(neo_stage_p / 0.14, 0.0, 1.0);
                if (card_vis <= 0.004) {
                    return;
                }
            } else if (it.idx == shelf_choice) {
                neo_origin_center = QPointF(x, center_y + breathe);
                neo_origin_h = h * scale;
                neo_origin_yaw = yaw;
            }
            q.save();
            q.setOpacity(q.opacity() * it.alpha * card_vis * BoxAlpha(g, it.is_front ? 1 : 0));
            NeoBoxParams bp;
            bp.center = QPointF(x, center_y);
            bp.width = w;
            bp.height = h;
            bp.depth = depth;
            bp.yaw_deg = yaw;
            bp.pitch_deg = 3.5;
            bp.scale = scale;
            bp.breathe_y = breathe;
            bp.bob = it.is_front ? 4.2 : 0.0;
            bp.corner = cm.corner;
            bp.draw_reflection = fg;
            bp.draw_sides = fg;
            bp.refl_alpha = fg ? (light_ground ? 0.18 : 0.30) * std::pow((it.frontness - 0.35) / 0.65, 1.35) : 0.0;
            bp.light_ground = light_ground;
            bp.body = tint.isValid() ? tint : cm.plastic;
            bp.accent = l.accent;
            bp.ground = l.ground;
            bp.cover = cov.first;
            bp.cover_refl = cov.second;
            bp.spine = sp;
            bp.spine_refl = sp_r;
            const QRectF bounds = PaintNeoBox3D(q, bp);
            if (it.is_front) {
                neo_sway_area = NeoSwayOf(bounds);
            }
            if (it.idx == shelf_choice && it.is_front) {
                PaintNeoCornerTicks(q, bounds, l.accent, 1.0, 9.5, 20.0);
            }
            q.restore();
            hits_out.append({bounds, 1, it.idx});
        } else {
            const double h = 230.0 * scale, w = 166.0 * scale;
            const double center_y = floor_y - 36.0 - h * 0.5 + y_ring + breathe;
            const QRectF card(x - w * 0.5, center_y - h * 0.5, w, h);
            if (it.is_front) {
                neo_sway_area = card.adjusted(-6, -12, 6, 12);
            }
            q.save();
            q.setOpacity(q.opacity() * it.alpha);
            q.setPen(QPen(it.is_front ? l.accent : l.rule, 1.0, Qt::DashLine));
            q.setBrush(Faded(l.raised, 0.94));
            q.drawRoundedRect(card, 5.0, 5.0);
            Put(q, ShelfFont(l.display, 14.0 * scale, 0.10), card.center().x(), card.center().y() + 4.0, QStringLiteral("＋ ADD GAME"), l.ink, 2);
            q.restore();
            hits_out.append({card, 1, it.idx});
        }
    };

    // At orbital rest, cache the non-front ring items into an offscreen QImage so idle breathing
    // redraws only the single front hero box per frame.
    const bool orb_resting = (neo_flow_pos == neo_flow_step) && tab_body_dx == 0.0;
    QString bg_key = QStringLiteral("%1|%2|%3|%4|%5|%6|")
                         .arg(l.key)
                         .arg(shelf_section)
                         .arg(shelf_choice)
                         .arg(device)
                         .arg(count)
                         .arg(JapaneseTitles() ? 1 : 0);
    for (const OrbItem& it : items) {
        if (!it.is_front && it.idx < count) {
            const Game& g = titles[it.idx].game;
            bg_key += QString::number(TitleCover(g).cacheKey()) + QLatin1Char(':') +
                      QString::number(ShelfSpine(g).cacheKey()) + (IsMissing(g) ? QLatin1Char('m') : QLatin1Char(','));
        }
    }

    p.save();
    p.setClipRect(stage_area, Qt::IntersectClip);
    if (orb_resting) {
        if (neo_flow_bg.isNull() || bg_key != neo_flow_bg_key) {
            const QSize px(static_cast<int>(std::ceil(stage_area.width() * device)), static_cast<int>(std::ceil(stage_area.height() * device)));
            QImage made(px, QImage::Format_ARGB32_Premultiplied);
            made.fill(Qt::transparent);
            QPainter q(&made);
            q.setRenderHints(QPainter::Antialiasing | QPainter::TextAntialiasing | QPainter::SmoothPixmapTransform);
            q.scale(device, device);
            q.translate(-stage_area.topLeft());
            neo_flow_bg_hits.clear();
            for (const OrbItem& it : items) {
                if (!it.is_front) {
                    paint_orb_card(q, it, neo_flow_bg_hits);
                }
            }
            q.end();
            neo_flow_bg = made;
            neo_flow_bg_key = bg_key;
        }
        p.drawImage(stage_area, neo_flow_bg, QRectF(neo_flow_bg.rect()));
        shelf_hits.append(neo_flow_bg_hits);
        for (const OrbItem& it : items) {
            if (it.is_front) {
                paint_orb_card(p, it, shelf_hits);
            }
        }
    } else {
        neo_flow_bg = QImage();
        for (const OrbItem& it : items) {
            paint_orb_card(p, it, shelf_hits);
        }
    }
    p.restore();

    // ---- Title readout & actions beneath the orbital carousel (y = 480..626) ----
    p.fillRect(QRectF(ShelfLeft, 480, area_w, 1), l.rule);
    if (l.beam) {
        PaintBeam(p, ShelfLeft, ShelfLeft + area_w, 480.5, l.ink, l.accent, dots_time);
    }
    if (shelf_choice < count) {
        const ShelfTitle& t = titles[shelf_choice];
        const Game& g = t.game;
        const TrackerTitle* tr = TrackerOf(g.id);
        const qint64 read = tr != nullptr ? tr->read : g.chars;
        const qint64 spent = tr != nullptr && tr->hours > 0 ? static_cast<qint64>(tr->hours * 3.6e6) : g.active_ms;
        const int pct = tr != nullptr && tr->total > 0 ? std::clamp(static_cast<int>(std::lround(100.0 * read / tr->total)), 0, 100) : -1;
        const QString sys = SystemShown(g, t.system).toUpper();
        const double id_end = ShelfLeft + Put(p, tiny, ShelfLeft, 504, QStringLiteral("%1 · %2").arg(sys, g.id.toUpper()), l.muted);
        const double jiten_end = PutJiten(p, tiny, id_end + 16, 504, RecordOf(g.id).figures, l.muted, area_w - 360 - (id_end + 16 - ShelfLeft));
        const double read_end = PutReadBy(p, tiny, jiten_end + 16, 504, HowRead(g), ReadColour(HowRead(g)), l.muted, true,
                                          ShelfLeft + area_w - 360 - jiten_end - 16, false, ReadSaid(g));
        if (ResumeSaved(g) > 0 && read_end + 16 < ShelfLeft + area_w - 360) {
            PutResumeMark(p, tiny, read_end + 10, 504, l.ink);
        }
        const QString said = ShelfTitleOf(g.id, g.title);
        const bool jp = HasJapanese(said);
        const QFont tface = jp ? ShelfFont(l.text, 28) : ShelfFont(l.display, 26, 0.03);
        PutHalo(p, tface, ShelfLeft, 546, Paint::Fit(jp ? said : said.toUpper(), tface, area_w - 360), l.ink, l.accent, dots_time, light_ground);

        const int dots_n = 20;
        const int lit_dots = pct >= 0 ? std::clamp(pct * dots_n / 100, 0, dots_n)
                                      : (read > 0 ? std::clamp(static_cast<int>(std::min<qint64>(read / 10000 + 1, dots_n)), 1, dots_n) : 0);
        p.save();
        p.setPen(Qt::NoPen);
        for (int d = 0; d < (ReadingMode() && !IsMissing(g) ? dots_n : 0); ++d) {
            p.setBrush(d < lit_dots ? (d >= std::max(0, lit_dots - 3) ? l.accent : l.ink) : Faded(l.muted, 0.26));
            p.drawEllipse(QPointF(ShelfLeft + 3 + d * 10.5, 578), 2.7, 2.7);
        }
        p.restore();
        Put(p, mono, ShelfLeft + (ReadingMode() ? dots_n * 10.5 + 16 : 0), 582,
            IsMissing(g) ? QString() : !ReadingMode() ? PlayedText(spent, g.last_day)
                           : QStringLiteral("%1 CH%2 · %3").arg(CountText(read), pct >= 0 ? QStringLiteral(" · %1%").arg(pct) : QString(), PlayClock(spent)), l.muted);

        const TitleReading& reading = ReadingOf(g.id);
        const bool has_log = reading.line_count > 0;
        const QRectF ckey(ShelfLeft + area_w - (has_log ? 316 : 186), 532, 180, 42);
        p.fillRect(ckey, ShelfHovered(3, 0) ? Faded(l.accent, 0.84) : l.accent);
        shelf_hits.append({ckey, 3, 0});
        Put(p, key_face, ckey.center().x(), ckey.center().y() + 4.0, KeyWord(g, read), KeyInk(l.accent, l.ground), 2);
        if (has_log) {
            const QRectF bkey(ckey.right() + 10, 532, 126, 42);
            p.setPen(QPen(ShelfHovered(24, 0) ? l.ink : l.rule, 1));
            p.setBrush(Qt::NoBrush);
            p.drawRect(bkey.adjusted(0.5, 0.5, -0.5, -0.5));
            shelf_hits.append({bkey, 24, 0});
            Put(p, key_face, bkey.center().x(), bkey.center().y() + 4.0, QStringLiteral("BACKLOG"), l.ink, 2);
        }
    } else {
        PutHalo(p, ShelfFont(l.display, 26, 0.03), ShelfLeft, 546, QStringLiteral("ADD GAME"), l.ink, l.accent, dots_time, light_ground);
    }

    // Console rail on the right.
    const QFont floor_font = FloorFont(l.display);
    const double floor_left = ShelfRight - FloorColumn + 18;
    p.fillRect(QRectF(floor_left - 12, ShelfTop + 10 + floor_at * FloorStep(sections.size()) + 10, 3, 17), l.accent);
    for (int i = 0; i <= sections.size(); ++i) {
        const double y = ShelfTop + 10 + i * FloorStep(sections.size());
        const bool here = i == shelf_section;
        const QString name = i == 0 ? QStringLiteral("ALL") : SystemLabel(library, sections[i - 1]).toUpper();
        const QString fit_name = Paint::Fit(name, floor_font, FloorColumn - 42);
        if (here) {
            PutHalo(p, floor_font, ShelfRight - 4, y + 22, fit_name, l.ink, l.accent, dots_time, light_ground, 1);
        } else {
            Put(p, floor_font, ShelfRight - 4, y + 22, fit_name, ShelfHovered(10, i) ? l.ink : Faded(l.muted, 0.72), 1);
        }
        Put(p, tiny, floor_left, y + 22, QString::number(SectionGames(i).size()), Faded(here ? l.ink : l.muted, 0.65));
        shelf_hits.append({QRectF(floor_left - 8, y, ShelfRight - floor_left + 8, FloorStep(sections.size()) - 2), 10, i});
    }

    p.restore();
    p.fillRect(QRectF(ShelfLeft, 646, ShelfRight - ShelfLeft, 1), l.rule);
    if (PaintNotice(p)) {
        return;
    }
    PutKeys(p, tiny, ShelfRight, 674,
            WithMusic({{QStringLiteral("←"), Qt::Key_Left}, {QStringLiteral("→ ORBIT"), Qt::Key_Right}, {QStringLiteral("↑"), Qt::Key_Up},
             {QStringLiteral("↓ CONSOLE"), Qt::Key_Down}, {QStringLiteral("ENTER OPEN"), Qt::Key_Return}, {QStringLiteral("Q / E TAB"), Qt::Key_E},
             {QStringLiteral("ESC QUIT"), Qt::Key_Escape}}));
}

void HomeWindow::PaintNeoStage(QPainter& p) {
    const ShelfLook& l = *shelf_look;
    const bool light_ground = l.ground.lightness() > 140;
    const QList<ShelfTitle>& titles = ShelfTitles();
    if (shelf_choice >= titles.size()) {
        return;
    }
    const double fp = std::clamp(neo_stage_p, 0.0, 1.0);
    if (fp <= 0.002) {
        return;
    }
    const ShelfTitle& title = titles[shelf_choice];
    const Game& game = title.game;
    const TitleRecord record = RecordOf(game.id);
    const QFont small = ShelfFont(l.mono, 11, 0.14);
    const QFont tiny = ShelfFont(l.mono, 9.5, 0.14);
    const QFont value = ShelfFont(l.mono, 12.5, 0.05);
    const double device = p.worldTransform().m11() * (p.device() != nullptr ? p.device()->devicePixelRatioF() : 1.0);

    // 1. Blurred shelf backdrop (captured once on enter) + translucent vignette wash: one picture at
    // the screen's pixels, made when either changes, so a frame only copies it.
    {
        const double ratio = p.device() != nullptr ? p.device()->devicePixelRatioF() : 1.0;
        const QRectF at = (p.worldTransform() * QTransform::fromScale(ratio, ratio)).mapRect(QRectF(0, 0, SheetW, SheetH));
        const QRect place(QPoint(qFloor(at.left()), qFloor(at.top())), QPoint(qCeil(at.right()) - 1, qCeil(at.bottom()) - 1));
        const QString key = QStringLiteral("%1 %2 %3x%4").arg(neo_stage_bg.cacheKey()).arg(l.ground.name()).arg(place.width()).arg(place.height());
        if (neo_stage_back_key != key) {
            neo_stage_back_key = key;
            // Without the blurred shelf the wash lets what is behind it through.
            QImage made(place.size(), neo_stage_bg.isNull() ? QImage::Format_ARGB32_Premultiplied : QImage::Format_RGB32);
            made.fill(neo_stage_bg.isNull() ? QColor(Qt::transparent) : l.ground);
            QPainter back(&made);
            back.setRenderHint(QPainter::SmoothPixmapTransform);
            back.scale(made.width() / static_cast<double>(SheetW), made.height() / static_cast<double>(SheetH));
            const QRectF sheet(0, 0, SheetW, SheetH);
            if (!neo_stage_bg.isNull()) {
                back.drawImage(sheet, neo_stage_bg, QRectF(neo_stage_bg.rect()));
            }
            QRadialGradient vig(QPointF(SheetW * 0.72, SheetH * 0.48), SheetW * 0.75);
            QColor c0 = l.ground;
            c0.setAlphaF(neo_stage_bg.isNull() ? 0.94 : 0.68);
            QColor c1 = l.ground;
            c1.setAlphaF(neo_stage_bg.isNull() ? 0.99 : 0.90);
            vig.setColorAt(0.0, c0);
            vig.setColorAt(1.0, c1);
            back.fillRect(sheet, vig);
            back.end();
            neo_stage_back = QPixmap::fromImage(made);
        }
        p.save();
        p.setOpacity(p.opacity() * fp);
        p.setWorldTransform(QTransform::fromScale(1 / ratio, 1 / ratio));
        p.drawPixmap(place.topLeft(), neo_stage_back);
        p.restore();
    }

    // 2. Right-column 360-degree spinning 3D molded box + true 3D reflection + inward corner ticks.
    const NeoCaseMetrics cm = NeoMetricsFor(title.system);
    const QPixmap raw_cover = TitleCover(game);
    const double aspect = !raw_cover.isNull() ? static_cast<double>(raw_cover.width()) / std::max(1, raw_cover.height()) : 0.71;
    double bh = 420.0;
    double bw = bh * std::clamp(aspect, 0.56, 1.12);
    if (bw > 370.0) {
        bw = 370.0;
        bh = bw / std::clamp(aspect, 0.56, 1.12);
    }
    QColor tint;
    CaseSpine(game, 8, &tint);
    const QPair<QPixmap, QPixmap> cov = FlowCover(game, QSizeF(bw, bh) * device * 1.15);
    const double depth = std::clamp(cm.depth * 1.25, 16.0, 30.0);
    const QPixmap sp = FlowSpine(game, QSizeF(depth, bh) * device * 1.15);
    const QPixmap sp_r = NeoSpineRefl(game, QSizeF(depth, bh) * device * 1.15);

    const double settle_w = std::clamp((fp - 0.52) / 0.48, 0.0, 1.0);
    const double breathe_y = std::sin(neo_breathe) * 5.2 * settle_w;
    const double breathe_yaw = std::cos(neo_breathe * 0.7) * 2.2 * settle_w;
    // Fly and jump smoothly along an upward arc from the case's live on-screen position while
    // spinning 360 degrees into the full-screen hero spot (and returning cleanly on close).
    const double spin_yaw = neo_stage_opening ? (neo_fly_yaw + (372.5 - neo_fly_yaw) * fp)
                                              : (neo_fly_yaw + (12.5 - neo_fly_yaw) * fp);
    const double hero_scale = neo_fly_scale + (1.0 - neo_fly_scale) * fp;
    const QPointF hero_center(ShelfRight - bw * 0.5 - 26.0, ShelfTop + bh * 0.5 + 10.0);
    const double arc_lift = -34.0 * std::sin(NeoPi * fp);
    const QPointF cur_center(neo_fly_center.x() + (hero_center.x() - neo_fly_center.x()) * fp,
                             neo_fly_center.y() + (hero_center.y() - neo_fly_center.y()) * fp + arc_lift);

    // Interactive hover tilt when pointer is near the 3D box.
    const QRectF tilt_zone(hero_center.x() - bw * 0.65, hero_center.y() - bh * 0.65, bw * 1.3, bh * 1.3);
    if (shelf_stage && tilt_zone.contains(neo_mouse_sheet)) {
        neo_tilt_tx = std::clamp((neo_mouse_sheet.x() - hero_center.x()) / (bw * 0.6), -1.0, 1.0) * 14.0;
        neo_tilt_ty = std::clamp((hero_center.y() - neo_mouse_sheet.y()) / (bh * 0.6), -1.0, 1.0) * 8.0;
    } else {
        neo_tilt_tx = 0.0;
        neo_tilt_ty = 0.0;
    }

    // Keep the flying 3D case at 100% opacity throughout flight and crossfade seamlessly into
    // the resting shelf/stage/oval case only during the final 14% landing overlap (zero flash).
    const double fly_vis = std::clamp(fp / 0.14, 0.0, 1.0);
    p.save();
    p.setOpacity(p.opacity() * fly_vis * BoxAlpha(game, 1));
    NeoBoxParams bp;
    bp.center = cur_center;
    bp.width = bw;
    bp.height = bh;
    bp.depth = depth;
    bp.yaw_deg = spin_yaw + breathe_yaw + neo_tilt_x * settle_w;
    bp.pitch_deg = 2.4 + neo_tilt_y * settle_w;
    bp.scale = hero_scale;
    bp.breathe_y = breathe_y;
    bp.bob = 5.2 * settle_w;
    bp.corner = cm.corner * 1.15;
    // Fade the floor reflection in smoothly as the box lands so it does not float mid-jump.
    const double refl_land = std::clamp((fp - 0.42) / 0.58, 0.0, 1.0);
    bp.refl_alpha = (light_ground ? 0.24 : 0.36) * refl_land * refl_land;
    bp.light_ground = light_ground;
    bp.body = tint.isValid() ? tint : cm.plastic;
    bp.accent = l.accent;
    bp.ground = l.ground;
    bp.cover = cov.first;
    bp.cover_refl = cov.second;
    bp.spine = sp;
    bp.spine_refl = sp_r;
    const QRectF hero_bounds = PaintNeoBox3D(p, bp);
    neo_sway_area = NeoSwayOf(hero_bounds);
    // Corner registration brackets animate smoothly inward from outside as the 360-degree spin finishes.
    const double lock = NeoEase(std::clamp((fp - 0.34) / 0.66, 0.0, 1.0));
    PaintNeoCornerTicks(p, hero_bounds, l.accent, lock, 11.0, 62.0);
    p.restore();
    if (fp > 0.5 && shelf_stage) {
        p.save();
        p.setOpacity(p.opacity() * NeoEase(std::clamp((fp - 0.5) / 0.5, 0.0, 1.0)));
        PaintBoxArtKey(p, hero_bounds, game);
        p.restore();
    }

    // 3. Left column: header, title, actions, telemetry facts, VNDB cast names, and footer.
    const double ui_alpha = NeoEase(std::clamp((fp - 0.16) / 0.84, 0.0, 1.0));
    p.save();
    p.setOpacity(p.opacity() * ui_alpha);
    p.translate((1.0 - ui_alpha) * -18.0, 0.0);

    double x = ShelfLeft;
    Put(p, small, x, 49, QStringLiteral("‹  LIBRARY"), ShelfHovered(4, 0) ? l.ink : l.muted);
    double right = ShelfRight;
    right -= Put(p, small, right, 49, shelf_minute, l.ink, 1);
    Put(p, small, right, 49, game.id.toUpper() + QStringLiteral(" · "), l.muted, 1);
    p.fillRect(QRectF(ShelfLeft, 64, ShelfRight - ShelfLeft, 1), l.rule);
    if (fp > 0.5) {
        shelf_hits.append({QRectF(ShelfLeft, 30, 140, 30), 4, 0});
    }

    const double column = (hero_center.x() - bw * 0.5 - 56.0) - ShelfLeft;
    const QString said = ShelfTitleOf(game.id, game.title);
    const bool japanese = HasJapanese(said);
    const QString name = japanese ? said : said.toUpper();
    const QRectF name_box(ShelfLeft, ShelfTop + 6, column, 168);
    int size = japanese ? 56 : 50;
    for (; size > 18; size -= 2) {
        const QFont face = japanese ? ShelfFont(l.text, size) : ShelfFont(l.display, size, 0.01);
        const QRectF need = QFontMetricsF(face).boundingRect(QRectF(0, 0, column, 2000), Qt::TextWordWrap | Qt::AlignLeft, name);
        if (need.height() <= name_box.height() && need.width() <= column + 1) {
            break;
        }
    }
    p.setFont(japanese ? ShelfFont(l.text, size) : ShelfFont(l.display, size, 0.01));
    p.setPen(l.ink);
    p.drawText(name_box, Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop, name);
    if (!japanese && HasJapanese(game.title)) {
        const QFont own = ShelfFont(l.text, 15);
        Put(p, own, ShelfLeft, name_box.bottom() + 22, Paint::Fit(ShelfName(game.title), own, column), l.muted);
    }

    const QRectF key(ShelfLeft, ShelfTop + 214, 280, 44);
    p.fillRect(key, ShelfHovered(3, 0) ? Faded(l.ink, 0.82) : l.ink);
    const TrackerTitle* tracked = TrackerOf(game.id);
    const qint64 read = tracked != nullptr ? tracked->read : game.chars;
    const QString day = tracked != nullptr ? std::max(tracked->last, game.last_day) : game.last_day;
    Put(p, ShelfFont(l.display, 13, 0.16), key.center().x(), key.center().y() + 4.8,
        KeyWord(game, read), l.ground, 2);
    if (fp > 0.5) {
        shelf_hits.append({key, 3, 0});
    }
    // Under it, the backlog, the game's settings and the way off the shelf (PaintGameKeys).
    const double keys_bottom = PaintGameKeys(p, ShelfLeft, key.bottom() + 12, ShelfLeft + column, shelf_choice, game, fp > 0.5);
    // Beside it, the last day read, and where it starts when it was quit with its place kept.
    const qint64 resume = ResumeSaved(game);
    if (!day.isEmpty()) {
        Put(p, small, key.right() + 22, resume > 0 ? key.top() + 17 : key.center().y() + 4, LastWord() + DayText(day, true),
            l.muted);
    }
    if (resume > 0) {
        PutResumeLine(p, small, key.right() + 22, day.isEmpty() ? key.center().y() + 4 : key.bottom() - 6, resume, l.ink, l.muted,
                      column - (key.right() + 22 - ShelfLeft));
    }
    if (tracked != nullptr && tracked->total > 0) {
        const QRectF bar(ShelfLeft, keys_bottom + 16, column, 2);
        p.fillRect(bar, l.rule);
        p.fillRect(QRectF(bar.left(), bar.top(), bar.width() * std::clamp(static_cast<double>(read) / tracked->total, 0.0, 1.0), bar.height()), l.accent);
    }

    // The figures, one line each with no rules between them: how hard and long the game is on
    // Jiten (or that it has no game script), then what was read of it. With the summary shown
    // whole they make way for it.
    if (neo_about_for != game.id) {
        neo_about_for = game.id;
        neo_about_full = false;
        neo_about_first = 0;
    }
    const ShownSummary shown_summary = SummaryOf(record);
    const bool about_full = neo_about_full && !shown_summary.text.isEmpty();
    double y = std::max(ShelfTop + 306, keys_bottom + 48);
    if (!about_full) {
    double ends = PutJiten(p, small, ShelfLeft, y, record.figures, l.muted, column);
    ends = PutReadBy(p, small, ends > ShelfLeft ? ends + 18 : ShelfLeft, y, HowRead(game), ReadColour(HowRead(game)), l.muted, true,
                     column - (ends - ShelfLeft) - 18, false, ReadSaid(game));
    if (ends > ShelfLeft) {
        y += 30;
    }
    QStringList figures;
    if (tracked != nullptr) {
        figures.append(tracked->total > 0 ? QStringLiteral("%1 OF %2 CH · %3%").arg(CountText(read), CountText(tracked->total))
                                                .arg(static_cast<int>(std::lround(100.0 * read / tracked->total)))
                                          : QStringLiteral("%1 CH").arg(CountText(read)));
        if (tracked->hours > 0) {
            figures.append(PlayClock(static_cast<qint64>(tracked->hours * 3.6e6)));
        }
        if (tracked->speed > 0) {
            figures.append(QStringLiteral("%1 AN HOUR").arg(CountText(tracked->speed)));
        }
        if (tracked->sessions > 0) {
            figures.append(QStringLiteral("%1 SESSIONS").arg(tracked->sessions));
        }
    } else if (!ReadingMode() && game.active_ms > 0) {
        figures.append(QStringLiteral("PLAY TIME  ") + PlayClock(game.active_ms));
    } else if (game.chars > 0) {
        const double hours = game.active_ms / 3.6e6;
        figures.append(QStringLiteral("%1 CH").arg(CountText(game.chars)));
        figures.append(PlayClock(game.active_ms));
        if (hours > 0.05) {
            figures.append(QStringLiteral("%1 AN HOUR").arg(CountText(static_cast<qint64>(game.chars / hours))));
        }
    }
    if (!figures.isEmpty()) {
        Put(p, value, ShelfLeft, y, Paint::Fit(figures.join(QStringLiteral(" · ")), value, column), l.ink);
        y += 30;
    }
    }

    // What the game is about, where its title record has a summary (VNDB's or ScreenScraper's).
    // Never cut without a way to read the rest: where it does not fit, its last line in sight
    // ends in "…" and MORE (M, or a click) shows it whole in the column, scrolled by the wheel
    // or up and down, until LESS or Esc.
    bool about_cut = false;
    if (!shown_summary.text.isEmpty()) {
        const QFont about = ShelfFont(l.text, 15);
        const double line_h = 24.0;
        // Every line of it, a half line between paragraphs (an empty entry).
        QStringList lines;
        for (const QString& paragraph : shown_summary.text.split(QStringLiteral("\n\n"), Qt::SkipEmptyParts)) {
            if (!lines.isEmpty()) {
                lines.append(QString());
            }
            if (HasJapanese(paragraph)) {
                // Japanese has no spaces between words: its lines break where the text allows.
                QTextLayout layout(paragraph.simplified(), about);
                QTextOption option;
                option.setWrapMode(QTextOption::WrapAtWordBoundaryOrAnywhere);
                layout.setTextOption(option);
                layout.beginLayout();
                for (QTextLine line = layout.createLine(); line.isValid(); line = layout.createLine()) {
                    line.setLineWidth(column);
                    lines.append(layout.text().mid(line.textStart(), line.textLength()));
                }
                layout.endLayout();
            } else {
                lines.append(Wrap(paragraph.simplified(), about, column, 100000));
            }
        }
        auto height_of = [&](int from, int to) {
            double h = 0;
            for (int i = from; i < to; ++i) {
                h += lines[i].isEmpty() ? line_h * 0.5 : line_h;
            }
            return h;
        };
        // How many lines from [from] fit in [room] of height.
        auto fitting = [&](int from, double room) {
            int to = from;
            while (to < lines.size() && height_of(from, to + 1) <= room + 0.5) {
                ++to;
            }
            return to;
        };
        y += 16;
        const QFont link = ShelfFont(l.mono, 11, 0.14);
        const double room = ShelfBottom + 4 - y - line_h * 0.2;
        int from = 0;
        int to = fitting(0, room);
        if (about_full) {
            // Whole: the column less a line for LESS, from the line scrolled to.
            const double whole_room = room - line_h;
            neo_about_most = 0;
            while (neo_about_most < lines.size() && fitting(neo_about_most, whole_room) < lines.size()) {
                ++neo_about_most;
            }
            neo_about_first = std::clamp(neo_about_first, 0, neo_about_most);
            from = neo_about_first;
            to = fitting(from, whole_room);
        } else if (to < lines.size()) {
            about_cut = true;
            to = std::max(1, fitting(0, room - line_h));
            while (to > 1 && lines[to - 1].isEmpty()) {
                --to;
            }
        }
        const double top = y;
        for (int i = from; i < to; ++i) {
            if (lines[i].isEmpty()) {
                y += line_h * 0.5;
                continue;
            }
            QString shown = lines[i];
            if (about_cut && i == to - 1) {
                shown = QFontMetricsF(about).elidedText(shown + QStringLiteral(" …"), Qt::ElideRight, column);
            }
            Put(p, about, ShelfLeft, y, shown, Faded(l.ink, 0.86));
            y += line_h;
        }
        if (about_full && neo_about_most > 0) {
            // Where the part in sight stands in the whole.
            const double track = height_of(0, lines.size());
            const QRectF bar(ShelfLeft + column + 14, top - 16, 2, room - line_h);
            p.fillRect(bar, l.rule);
            p.fillRect(QRectF(bar.left(), bar.top() + bar.height() * height_of(0, from) / track, bar.width(),
                              bar.height() * height_of(from, to) / track),
                       l.ink);
        }
        if (!shown_summary.credit.isEmpty()) {
            // Where the text is from, as its licence asks, on the line of MORE or under the text.
            const double at = about_full ? ShelfBottom - line_h * 0.2 : y + 2;
            Put(p, link, ShelfLeft + column, at, shown_summary.credit, l.muted, 1);
        }
        if (about_cut || about_full) {
            const QString word = about_full ? QStringLiteral("LESS") : QStringLiteral("MORE");
            const double at = about_full ? ShelfBottom - line_h * 0.2 : y + 2;
            const double w = QFontMetricsF(link).horizontalAdvance(word);
            const QRectF box(ShelfLeft - 6, at - 18, w + 12, 26);
            Put(p, link, ShelfLeft, at, word, ShelfHovered(31, 0) ? l.ink : SmallAccent(ColoursOf(l)));
            if (fp > 0.5) {
                shelf_hits.append({box, 31, 0});
            }
        }
    }

    p.fillRect(QRectF(ShelfLeft, 646, ShelfRight - ShelfLeft, 1), l.rule);
    neo_about_more = about_cut;
    if (PaintNotice(p)) {
        p.restore();
        return;
    }
    Put(p, small, ShelfLeft, 674, SystemShown(game, title.system).toUpper(), l.ink);
    QList<QPair<QString, int>> stage_keys{{QStringLiteral("ENTER ") + KeyWord(game, read), Qt::Key_Return},
                                          {QStringLiteral("←"), Qt::Key_Left}, {QStringLiteral("→ NEXT GAME"), Qt::Key_Right},
                                          {QStringLiteral("↑ LIBRARY"), Qt::Key_Up}};
    if (ReadingMode() && !IsMissing(game)) {
        stage_keys.append({QStringLiteral("↓ BACKLOG"), Qt::Key_Down});
    }
    if (ArtMissing(game)) {
        stage_keys.append({QStringLiteral("F BOX ART"), Qt::Key_F});
    }
    if (about_full) {
        // Up and down scroll the summary while it is whole.
        stage_keys.removeIf([](const QPair<QString, int>& one) { return one.second == Qt::Key_Up || one.second == Qt::Key_Down; });
        if (neo_about_most > 0) {
            stage_keys.append({QStringLiteral("↑↓ SCROLL"), Qt::Key_Down});
        }
    }
    if (about_cut || about_full) {
        stage_keys.append({about_full ? QStringLiteral("M LESS") : QStringLiteral("M MORE"), Qt::Key_M});
    }
    stage_keys.append({QStringLiteral("DEL REMOVE"), Qt::Key_Delete});
    stage_keys.append({QStringLiteral("F2 SETTINGS"), Qt::Key_F2});
    PutKeys(p, tiny, ShelfRight, 674, stage_keys);
    p.restore();
}
