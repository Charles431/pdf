#include "formula.h"
#include <QDir>
#include <QRawFont>
#include <QJsonObject>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QtEndian>
#include <cmath>

namespace studio {
namespace {
[[noreturn]] void invalid() {
    throw tr2("公式不完整或含不支持的语法。已保留输入，可修正或切换为纯文本。",
              "Incomplete or unsupported formula. Input kept. Correct it or select Plain text.");
}
void require(bool ok) {
    if (!ok)
        invalid();
}

// Only installed, explicitly approved faces. No font paths or commands from input.
QRawFont face(const QString& key) {
    static const QStringList whitelist{"Deng",    "Dengb",   "msyh",    "simsun",  "simhei",
                                       "simkai",  "simfang", "times",   "timesi",  "arial",
                                       "arialbd", "cour",    "calibri", "seguisym"};
    if (!whitelist.contains(key))
        return {};
    thread_local QHash<QString, QRawFont> cache;
    if (!cache.contains(key)) {
        const auto suffix = key == "msyh" || key == "simsun" ? ".ttc" : ".ttf";
        QRawFont f(QDir(qEnvironmentVariable("WINDIR")).filePath("Fonts/" + key + suffix), 1024,
                   QFont::PreferNoHinting);
        auto os = f.fontTable("OS/2");
        if (os.size() < 10 || (qFromBigEndian<quint16>(os.constData() + 8) & 0x0306))
            f = QRawFont();
        cache.insert(key, f);
    }
    return cache.value(key);
}
struct Box {
    double w = 0, up = 0, down = 0;
    QPainterPath path;
    bool limits = false;
    void add(const Box& b, double x, double y = 0, double s = 1) {
        if (!b.path.isEmpty())
            path.addPath(QTransform(s, 0, 0, s, x, y).map(b.path));
        w = qMax(w, x + s * b.w);
        up = qMax(up, b.up * s - y);
        down = qMax(down, b.down * s + y);
    }
    void bar(QRectF r) {
        path.addRect(r);
        up = qMax(up, -r.top());
        down = qMax(down, r.bottom());
        w = qMax(w, r.right());
    }
};
Box glyphs(QString text, QString font, bool math = false) {
    Box box;
    auto primary = face(font.isEmpty() ? "Deng" : font);
    for (QChar c : text) {
        QRawFont raw = primary;
        if (!raw.isValid() || !raw.supportsCharacter(c.unicode())) {
            for (auto fallback : {"times", "seguisym", "Deng", "msyh", "simsun"}) {
                raw = face(fallback);
                if (raw.isValid() && raw.supportsCharacter(c.unicode()))
                    break;
            }
        }
        check(c.isPrint() && !c.isSurrogate() && raw.isValid() && raw.supportsCharacter(c.unicode()),
              "存在缺字或不支持的字符，已保留输入。", "Missing or unsupported glyph. Input kept.");
        auto ids = raw.glyphIndexesForString(QString(c));
        require(ids.size() == 1 && ids.front());
        auto ink = QTransform(1. / 1024, 0, 0, 1. / 1024, box.w, 0).map(raw.pathForGlyph(ids[0]));
        box.path.addPath(ink);
        box.w += raw.advancesForGlyphIndexes(ids)[0].x() / 1024.;
        if (math)
            box.w = qMax(box.w, ink.boundingRect().right() + .018);
    }
    auto r = box.path.boundingRect();
    box.up = qMax(.45, -r.top());
    box.down = qMax(.035, r.bottom());
    return box;
}
Box fraction(const Box& a, const Box& b) {
    require(!a.path.isEmpty() && !b.path.isEmpty());
    Box out;
    const double s = .87, w = qMax(a.w, b.w) * s + .32;
    out.add(a, (w - a.w * s) / 2, -.41 - a.down * s, s);
    out.bar({.035, -.265, w - .07, .05});
    out.add(b, (w - b.w * s) / 2, -.065 + b.up * s, s);
    out.w = w;
    return out;
}
Box radical(const Box& a) {
    require(!a.path.isEmpty());
    Box out;
    const double bottom = a.down + .065, top = -a.up - .14;
    out.add(a, .73);
    QPainterPath shape;
    shape.moveTo(.015, bottom - .38);
    shape.lineTo(.205, bottom - .48);
    shape.lineTo(.364, bottom - .15);
    shape.lineTo(.602, top);
    shape.lineTo(out.w + .065, top);
    shape.lineTo(out.w + .065, top + .048);
    shape.lineTo(.647, top + .048);
    shape.lineTo(.404, bottom);
    shape.lineTo(.338, bottom);
    shape.lineTo(.165, bottom - .389);
    shape.lineTo(.038, bottom - .337);
    shape.closeSubpath();
    out.path.addPath(shape);
    out.up = -top;
    out.down = bottom;
    out.w += .11;
    return out;
}
const QHash<QString, QString>& symbols() {
    static const QHash<QString, QString> map = [] {
        QHash<QString, QString> m;
        const auto keys =
            QString("alpha beta gamma delta epsilon zeta eta theta iota kappa lambda mu nu xi omicron pi rho "
                    "sigma tau upsilon phi chi psi omega Gamma Delta Theta Lambda Xi Pi Sigma Upsilon Phi "
                    "Psi Omega varepsilon varphi pm mp times cdot div le leq ge geq ne neq approx equiv "
                    "infty partial nabla to rightarrow leftarrow Rightarrow in notin subset cup cap forall "
                    "exists sqrtSymbol sum int prod oint iint ldots cdots circ propto sim perp angle")
                .split(' ');
        const QString values =
            "αβγδεζηθικλμνξοπρστυφχψωΓΔΘΛΞΠΣΥΦΨΩϵϕ±∓×⋅÷≤≤≥≥≠≠≈≡∞∂∇→→←⇒∈∉⊂∪∩∀∃√∑∫∏∮∬…⋯∘∝∼⊥∠";
        for (int i = 0; i < keys.size() && i < values.size(); ++i)
            m.insert(keys[i], QString(values[i]));
        return m;
    }();
    return map;
}
Box symbol(QString c) {
    if (c == "-")
        c = "−";
    if (c == "*")
        c = "⋅";
    if (QString("∑∏∫∮∬").contains(c)) {
        Box out;
        auto b = glyphs(c, "times", true);
        double s = 1.42 / (b.up + b.down);
        out.add(b, .06, (b.up - b.down) * s * .5 - .25, s);
        out.w += .08;
        out.limits = c == "∑" || c == "∏";
        return out;
    }
    bool op = QString("+=−±∓×⋅÷≤≥≠≈≡<>→←⇒∈∉∪∩").contains(c);
    bool italic = c.size() == 1 && c.at(0).isLetter() && c.at(0).unicode() < 1024;
    Box out;
    out.add(glyphs(c, italic ? "timesi" : "times", true), op ? .112 : 0);
    if (op)
        out.w += .112;
    return out;
}
struct Parser {
    QString str;
    int pos = 0, depth = 0;
    struct Scope {
        int& d;
        explicit Scope(int& n) : d(n) { require(++d <= 40); }
        ~Scope() { --d; }
    };
    QChar peek() const { return pos < str.size() ? str[pos] : QChar(); }
    bool starts(QStringView value) const { return QStringView(str).mid(pos).startsWith(value); }
    bool take(QStringView value) {
        if (!starts(value))
            return false;
        pos += value.size();
        return true;
    }
    void space() {
        while (peek().isSpace())
            ++pos;
    }
    QString name() {
        int start = pos;
        while (peek().unicode() < 128 && peek().isLetter())
            ++pos;
        return str.mid(start, pos - start);
    }
    QString literal() {
        space();
        require(take(u"{"));
        int stop = str.indexOf('}', pos);
        require(stop >= pos);
        auto s = str.mid(pos, stop - pos);
        pos = stop + 1;
        require(!s.contains('{') && !s.contains('\\'));
        return s;
    }
    Box group(QChar end = '}') {
        bool d = degreeStop, c = commaStop;
        degreeStop = end == ']';
        commaStop = end == ',';
        auto b = row();
        degreeStop = d;
        commaStop = c;
        require(peek() == end && !b.path.isEmpty());
        ++pos;
        return b;
    }
    Box requiredGroup() {
        space();
        require(take(u"{"));
        return group();
    }
    Box matrix() {
        auto env = literal();
        require(QStringList{"matrix", "pmatrix", "bmatrix", "vmatrix", "aligned", "align", "align*",
                            "gathered", "cases", "split", "equation", "equation*"}
                    .contains(env));
        QList<QList<Box>> rows;
        QList<double> widths;
        for (;;) {
            QList<Box> line;
            do {
                require(line.size() < 32);
                auto cell = row();
                if (widths.size() <= line.size())
                    widths.append(0.);
                widths[line.size()] = qMax(widths[line.size()], cell.w);
                line.append(cell);
            } while (take(u"&"));
            require(rows.size() < 96);
            rows.append(line);
            if (!take(u"\\\\"))
                break;
            space();
            if (starts(u"\\end"))
                break;
        }
        require(take(u"\\end") && literal() == env);
        bool align = env.startsWith("align") || env == "split";
        bool bracket = env == "pmatrix" || env == "bmatrix" || env == "vmatrix" || env == "cases";
        double y = 0;
        Box body;
        for (const auto& line : rows) {
            double above = .68, below = .14;
            for (auto& b : line) {
                above = qMax(above, b.up);
                below = qMax(below, b.down);
            }
            y += above;
            double x = 0;
            for (int i = 0; i < line.size(); ++i) {
                double shift = (widths[i] - line[i].w) * (align ? (i % 2 ? 0. : 1.) : .5);
                body.add(line[i], x + shift, y);
                x += widths[i] + (align ? .08 : .62);
            }
            y += below + .31;
        }
        double h = y - .18;
        Box out;
        out.add(body, bracket ? .5 : 0, -h / 2 - .19);
        if (bracket) {
            auto left = glyphs(env == "pmatrix"   ? "("
                               : env == "bmatrix" ? "["
                               : env == "cases"   ? "{"
                                                  : "|",
                               "times");
            auto right = glyphs(env == "pmatrix" ? ")" : env == "bmatrix" ? "]" : "|", "times");
            auto edge = [&](Box b, double x) {
                auto r = b.path.boundingRect();
                double sy = h / r.height();
                out.path.addPath(QTransform(1, 0, 0, sy, x, -.25 - h / 2 - sy * r.top()).map(b.path));
                out.w = qMax(out.w, x + b.w);
            };
            edge(left, .03);
            if (env != "cases")
                edge(right, out.w + .15);
            out.up = h / 2 + .25;
            out.down = h / 2 - .25;
        }
        return out;
    }
    Box atom(bool script = false) {
        Scope safe(depth);
        space();
        require(!peek().isNull());
        if (take(u"{"))
            return group();
        if (take(u"sqrt("))
            return radical(group(')'));
        if (take(u"frac(")) {
            auto top = group(',');
            auto bottom = group(')');
            return fraction(top, bottom);
        }
        if (take(u"(")) {
            auto inner = group(')');
            Box out = symbol("(");
            out.add(inner, out.w);
            out.add(symbol(")"), out.w);
            return out;
        }
        if (take(u"\\")) {
            auto cmd = name();
            if (cmd.isEmpty()) {
                require(!peek().isNull());
                auto ch = peek();
                ++pos;
                if (QString(",;: !").contains(ch))
                    return Box{ch == '!' ? 0. : .17};
                require(QString("{}%#$&_|\\").contains(ch));
                return symbol(ch);
            }
            if (cmd == "begin")
                return matrix();
            if (cmd == "frac" || cmd == "dfrac" || cmd == "tfrac") {
                auto a = requiredGroup();
                auto b = requiredGroup();
                return fraction(a, b);
            }
            if (cmd == "sqrt") {
                space();
                if (take(u"[")) {
                    auto degree = group(']');
                    Box result = radical(requiredGroup());
                    result.add(degree, 0, -.5, .46);
                    return result;
                }
                return radical(requiredGroup());
            }
            if (cmd == "left" || cmd == "right" || cmd == "displaystyle" || cmd == "limits" ||
                cmd == "noindent")
                return {};
            if (cmd == "quad" || cmd == "qquad")
                return Box{cmd == "quad" ? 1. : 2.};
            if (cmd == "text" || cmd == "mathrm" || cmd == "operatorname")
                return glyphs(literal(), "times");
            if (QStringList{"sin", "cos", "tan", "log", "ln", "lim", "min", "max", "exp", "arctan"}.contains(
                    cmd))
                return glyphs(cmd, "times");
            require(symbols().contains(cmd));
            return symbol(symbols().value(cmd));
        }
        if (!script && peek().isDigit()) {
            int start = pos;
            while (peek().isDigit())
                ++pos;
            if (peek() == '.' && pos + 1 < str.size() && str[pos + 1].isDigit()) {
                ++pos;
                while (peek().isDigit())
                    ++pos;
            }
            return glyphs(str.mid(start, pos - start), "times", true);
        }
        if (peek().isLetter() && peek().unicode() < 128) {
            int prev = pos;
            auto word = name();
            if (symbols().contains(word))
                return symbol(symbols().value(word));
            if (QStringList{"sin", "cos", "tan", "log", "lim", "ln", "exp"}.contains(word))
                return glyphs(word, "times");
            pos = prev;
        }
        auto ch = peek();
        ++pos;
        require(!QString("}^_$#&").contains(ch));
        return symbol(ch);
    }
    Box scripted() {
        auto base = atom();
        space();
        if (take(u"\\limits")) {
            base.limits = true;
            space();
        }
        std::optional<Box> sup, sub;
        while (peek() == '^' || peek() == '_') {
            auto& here = peek() == '^' ? sup : sub;
            require(!here && !base.path.isEmpty());
            ++pos;
            space();
            if (take(u"("))
                here = group(')');
            else
                here = atom(true);
            require(!here->path.isEmpty());
            space();
        }
        if (!sup && !sub)
            return base;
        Box out;
        if (base.limits) {
            double w = std::max({base.w, sup ? sup->w * .67 : 0., sub ? sub->w * .67 : 0.});
            out.add(base, (w - base.w) / 2);
            if (sup)
                out.add(*sup, (w - sup->w * .67) / 2, -base.up - .1 - sup->down * .67, .67);
            if (sub)
                out.add(*sub, (w - sub->w * .67) / 2, base.down + .10 + sub->up * .67, .67);
            out.w += .1;
        } else {
            out = base;
            if (sup)
                out.add(*sup, base.w + .02, -qMax(.43, base.up - .28) - sup->down * .67, .67);
            if (sub)
                out.add(*sub, base.w + .02, qMax(.22, base.down + .09) + qMax(0., sub->up * .67 - .4), .67);
        }
        return out;
    }
    Box row() {
        Scope safe(depth);
        Box result;
        for (;;) {
            space();
            if (peek().isNull() || peek() == '}' || peek() == ')' || peek() == '&' || starts(u"\\\\") ||
                starts(u"\\end") || (peek() == ']' && degreeStop) || (peek() == ',' && commaStop))
                break;
            auto term = scripted();
            if (take(u"/"))
                term = fraction(term, scripted());
            result.add(term, result.w);
        }
        return result;
    }
    bool degreeStop = false, commaStop = false;
    Box parse() {
        Box b;
        double y = 0;
        do {
            auto part = row();
            require(!part.path.isEmpty());
            if (!b.path.isEmpty())
                y = b.down + .36 + part.up;
            b.add(part, 0, y);
        } while (take(u"\\\\"));
        require(pos == str.size());
        return b;
    }
};

bool bareMath(QString line) {
    auto text = line.trimmed();
    if (text.isEmpty() || text.contains('$') || text.contains("://") || text.contains(":\\") ||
        text.contains(';') || text.contains("++") || text.contains("==") || text.contains("//") ||
        text.contains("->") || text.contains("::") || text.startsWith('#'))
        return false;
    static const QRegularExpression tex(
        R"(^\s*(?:\\[A-Za-z]+|[a-zA-Z0-9()+*/= ^_{}\[\].-]*\\(?:frac|dfrac|sqrt|int|sum|begin|pi|alpha|beta)\b))");
    if (text.startsWith("\\\\"))
        return false;
    if (tex.match(text).hasMatch())
        return true;
    static const QRegularExpression letters(R"([A-Za-z]{2,})");
    static const QRegularExpression chars(R"(^[a-zA-Z0-9πΣα-ωΔ√+\-*/= ^_().{},<>]+$)");
    static const QRegularExpression signal(
        R"([a-zA-Zπ-ω]\s*[\^_]|(?:sqrt|frac)\(|[\^_]\{|\b(?:sum|int)_|[a-zA-Z]\s*=\s*[^=]*[+*/^-])");
    static const QRegularExpression ratio(
        R"(^(?:[a-zA-Z]\s*=\s*)?(?:\([a-zA-Z0-9 +*-]+\)|[a-zA-Z])\s*/\s*(?:\([a-zA-Z0-9 +*-]+\)|[a-zA-Z0-9])$)");
    if (ratio.match(text).hasMatch())
        return true;
    if (!chars.match(text).hasMatch() || !signal.match(text).hasMatch())
        return false;
    auto words = letters.globalMatch(text);
    while (words.hasNext()) {
        auto word = words.next().captured();
        if (!symbols().contains(word) &&
            !QStringList{"sqrt", "frac", "sin", "cos", "tan", "log", "ln", "lim", "exp", "dx", "dy", "dt"}
                 .contains(word))
            return false;
    }
    return true;
}
} // namespace
QPainterPath Composition::outlines() const {
    QPainterPath p = math;
    p.addPath(prose);
    p.setFillRule(Qt::WindingFill);
    return p;
}
Composition compose(const QString& source, double size, MathMode mode, QString font, double leading,
                    double available) {
    check(!source.trimmed().isEmpty() && source.size() <= 4096 && size >= .5 && size <= 500 && leading >= 0 &&
              leading <= 1000 && !source.contains(QChar(0)),
          "请输入 1 至 4096 个字符，字号 0.5 至 500。", "Enter 1–4096 characters, size 0.5–500.");
    QString text = source;
    text.replace("\r\n", "\n").replace('\r', '\n');
    Composition result;
    result.rich = text.contains('\n') || mode == MathMode::Formula;
    struct Part {
        QString content;
        bool math;
    };
    QList<QList<Part>> lines;
    QList<Part> current;
    auto newline = [&] {
        lines.append(current);
        current.clear();
    };
    auto append = [&](QString s, bool math) {
        if (math)
            result.rich = true;
        if (!s.isEmpty())
            current.append({s, math});
    };
    bool fenced = false;
    for (int i = 0; i < text.size();) {
        if (text[i] == '\n') {
            newline();
            ++i;
            continue;
        }
        int end = text.indexOf('\n', i);
        if (end < 0)
            end = text.size();
        auto line = text.mid(i, end - i);
        if (line.trimmed().startsWith(QString(3, QChar(96))))
            fenced = !fenced;
        if (mode == MathMode::Plain || (mode == MathMode::Auto && (fenced || line.contains(QChar(96))))) {
            append(line, false);
            i = end;
            continue;
        }
        static const QRegularExpression opener(R"(\\[\[(]|\$\$|(?<![\\$])\$(?![\s$]))");
        auto found = opener.match(line);
        if (!found.hasMatch()) {
            if (line.trimmed().startsWith("\\begin{")) {
                auto env = line.trimmed().section('{', 1, 1).section('}', 0, 0);
                auto close = "\\end{" + env + "}";
                int stop = text.indexOf(close, i);
                require(stop >= 0);
                auto part = text.mid(i, stop + close.size() - i);
                append(part, true);
                i += part.size();
                continue;
            }
            if (mode == MathMode::Auto && line.contains(QRegularExpression(R"(\p{Han})")) &&
                !line.contains(":\\") && !line.contains("://") && !line.contains(';') &&
                !line.contains("++")) {
                // Delimiter-free equations in Chinese. Only convert self-contained strong matches.
                static const QRegularExpression span(R"([A-Za-z0-9πΣα-ωΔ√+\-*/= ^_().{},<>\\]+)");
                auto parts = span.globalMatch(line);
                int offset = 0;
                while (parts.hasNext()) {
                    auto part = parts.next();
                    auto value = part.captured().trimmed();
                    if (value.isEmpty() || !bareMath(value))
                        continue;
                    int start = part.capturedStart() + part.captured().indexOf(value);
                    append(line.mid(offset, start - offset), false);
                    append(value, true);
                    offset = start + value.size();
                }
                append(line.mid(offset), false);
            } else
                append(line, mode == MathMode::Formula || (current.isEmpty() && bareMath(line)));
            i = end;
            continue;
        }
        auto open = found.captured();
        QString close = open == "\\[" ? "\\]" : open == "\\(" ? "\\)" : open;
        int start = i + found.capturedEnd(), stop = text.indexOf(close, start);
        if (open == "$" && (stop < 0 || stop > end || text[stop - 1].isSpace() ||
                            (stop + 1 < text.size() && text[stop + 1] == '$'))) {
            if ((stop < 0 || stop > end) && bareMath(text.mid(start, end - start)))
                invalid();
            append(text.mid(i, start - i), false);
            i = start;
            continue;
        }
        require(stop > start);
        auto code = text.mid(start, stop - start);
        static const QRegularExpression currency(R"(^[\d,.]+(?:\s|$))");
        if (open == "$" && currency.match(code).hasMatch()) {
            append(text.mid(i, start - i), false);
            i = start;
            continue;
        }
        append(line.left(found.capturedStart()), false);
        bool display = open == "$$" || open == "\\[";
        if (display && !current.isEmpty())
            newline();
        append(code, true);
        i = stop + close.size();
        if (display && i < text.size() && text[i] != '\n')
            newline();
    }
    newline();
    if (result.rich && available > size * 2 && available < 50000) {
        // Break prose before the page edge. Keep formulas atomic and remember the
        // unwrapped source. An oversized formula still goes through the bounds check.
        QList<QList<Part>> wrapped;
        const double limit = (available - 2) / size;
        for (const auto& line : lines) {
            QList<Part> row;
            double x = 0;
            auto piece = [&](const QString& s, bool math, double width) {
                if (x > 0 && x + width > limit) {
                    wrapped.append(row);
                    row.clear();
                    x = 0;
                }
                if (!math && !row.isEmpty() && !row.last().math)
                    row.last().content += s;
                else
                    row.append({s, math});
                x += width;
            };
            for (const auto& part : line) {
                if (part.math) {
                    piece(part.content, true, Parser{part.content}.parse().w);
                    continue;
                }
                static const QRegularExpression words(R"([a-zA-Z0-9]+|.)");
                auto tokens = words.globalMatch(part.content);
                while (tokens.hasNext()) {
                    auto s = tokens.next().captured();
                    piece(s, false, glyphs(s, font).w);
                }
            }
            wrapped.append(row);
        }
        lines = std::move(wrapped);
    }
    double y = 0, lastBelow = 0;
    bool first = true;
    for (const auto& line : lines) {
        double x = 0, above = .78 * size, below = .21 * size;
        QPainterPath math, plain;
        QList<Prose> runs;
        for (const auto& part : line) {
            Box b = part.math ? Parser{part.content}.parse() : glyphs(part.content, font);
            auto path = QTransform(size, 0, 0, size, x, 0).map(b.path);
            if (part.math)
                math.addPath(path);
            else {
                plain.addPath(path);
                if (!part.content.trimmed().isEmpty())
                    runs.append({part.content, {x, 0}});
            }
            above = qMax(above, b.up * size);
            below = qMax(below, b.down * size);
            x += b.w * size;
        }
        if (!first)
            y += qMax(leading, lastBelow + above + .30 * size);
        first = false;
        lastBelow = below;
        for (auto r : runs) {
            r.origin.setY(y);
            result.runs.append(r);
        }
        result.prose.addPath(plain.translated(0, y));
        result.math.addPath(math.translated(0, y));
        result.box = result.box.united(QRectF(0, y - above, x, above + below));
        require(result.math.elementCount() + result.prose.elementCount() < 350000);
    }
    result.box = result.box.united(result.outlines().boundingRect()).adjusted(-1, -1, 1, 1);
    require(result.box.width() < 50000 && result.box.height() < 50000);
    return result;
}

QByteArray encodeStyle(const QString& text, const QString& font, double size, QColor color, MathMode mode,
                       double leading) {
    return QJsonDocument(QJsonObject{{"v", 1},
                                     {"text", text},
                                     {"font", font},
                                     {"size", size},
                                     {"ink", color.name(QColor::HexArgb)},
                                     {"mode", int(mode)},
                                     {"leading", leading}})
        .toJson(QJsonDocument::Compact)
        .toBase64();
}
bool decodeStyle(QByteArray bytes, Object& o) {
    if (bytes.isEmpty() || bytes.size() > 50000)
        return false;
    auto json = QJsonDocument::fromJson(QByteArray::fromBase64(bytes)).object();
    o.text = json["text"].toString();
    o.font = json["font"].toString();
    o.color = QColor(json["ink"].toString());
    o.size = json["size"].toDouble();
    int mode = json["mode"].toInt(-1);
    o.leading = json["leading"].toDouble();
    if (json["v"].toInt() != 1 || o.text.isEmpty() || o.text.size() > 4096 || mode < 0 || mode > 2 ||
        !o.color.isValid() || !(o.size >= .5 && o.size <= 500) || o.leading < 0 || o.leading > 1000 ||
        o.font.size() > 32)
        return false;
    o.composed = true;
    o.mode = MathMode(mode);
    return true;
}
bool readComposition(FPDF_PAGEOBJECT obj, Object& out) {
    if (FPDFPageObj_CountMarks(obj) != 1)
        return false;
    auto mark = FPDFPageObj_GetMark(obj, 0);
    unsigned long size = 0;
    if (!mark || !FPDFPageObjMark_GetParamBlobValue(mark, "StudioSource", nullptr, 0, &size) || !size ||
        size > 50000)
        return false;
    QByteArray data(size, 0);
    return FPDFPageObjMark_GetParamBlobValue(mark, "StudioSource",
                                             reinterpret_cast<unsigned char*>(data.data()), size, &size) &&
           decodeStyle(data, out);
}
QString pathStream(const QPainterPath& path, QColor ink) {
    auto number = [](double n) { return QString::number(n, 'f', 4) + ' '; };
    // PDFium 8206 installs /GS in the AP resources for nonopaque annotations.
    // Apply it explicitly inside the appearance, including in external readers.
    QString s = QString(ink.alpha() < 255 ? "q /GS gs " : "q ") + number(ink.redF()) + number(ink.greenF()) +
                number(ink.blueF()) + "rg\n";
    for (int i = 0; i < path.elementCount(); ++i) {
        auto pt = path.elementAt(i);
        s += number(pt.x) + number(pt.y);
        if (pt.isMoveTo())
            s += "m\n";
        else if (pt.isLineTo())
            s += "l\n";
        else if (pt.isCurveTo()) {
            for (int j = 0; j < 2; ++j) {
                auto p = path.elementAt(++i);
                s += number(p.x) + number(p.y);
            }
            s += "c\n";
        }
    }
    return s + "f Q\n";
}
} // namespace studio
