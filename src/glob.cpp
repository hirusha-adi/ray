#include "glob.h"
#include <QRegularExpression>
#include <algorithm>
#include <fnmatch.h>

namespace
{
// Bound the cross product before allocating it. Reject the whole pattern on
// overflow, since accepting a truncated set would give misleading results.
constexpr int maxAlternatives = 128;
constexpr int maxDepth = 12;
constexpr int maxLength = 512;

QStringList sequence(QStringView body)
{
    static const QRegularExpression range(R"(^(-?\d{1,9}|[a-z])\.\.(-?\d{1,9}|[a-z])(?:\.\.(-?\d{1,9}))?$)");
    const auto m = range.matchView(body);
    if (!m.hasMatch())
        return {};
    const auto left = m.capturedView(1), right = m.capturedView(2);
    const bool letters = left.front().isLetter();
    if (right.front().isLetter() != letters)
        return {};
    const int first = letters ? left.front().unicode() : left.toInt();
    const int last = letters ? right.front().unicode() : right.toInt();
    const int step = m.hasCaptured(3) ? std::abs(m.captured(3).toInt()) : 1;
    if (!step)
        return {};
    const bool padded = (left.size() > 1 && left.startsWith('0')) || (right.size() > 1 && right.startsWith('0'));
    const int width = padded ? qMax(left.size(), right.size()) : 0;
    QStringList options;
    for (int i = first; first <= last ? i <= last : i >= last; i += first <= last ? step : -step) {
        options << (letters ? QString(QChar(i)) : QString("%1").arg(i, width, 10, QChar('0')));
        if (options.size() > maxAlternatives)
            break;
    }
    return options;
}

// A standalone ** component can absorb any number of directories, including
// zero. Remember just the last ** so retries never recurse through the tree.
bool pathMatch(const QList<QByteArray> &pattern, const QList<QByteArray> &path)
{
    qsizetype i = 0, j = 0, star = -1, restart = 0;
    while (j < path.size()) {
        if (i < pattern.size() && pattern[i] == "**") {
            star = i++;
            restart = j;
        } else if (i < pattern.size() && !fnmatch(pattern[i].constData(), path[j].constData(), FNM_PERIOD)) {
            ++i;
            ++j;
        } else if (star >= 0 && !path[restart].startsWith('.')) {
            i = star + 1;
            j = ++restart;
        } else
            return false;
    }
    while (i < pattern.size() && pattern[i] == "**")
        ++i;
    return i == pattern.size();
}
} // namespace

QString Glob::fold(QString text)
{
    text = text.toCaseFolded();
    if (std::any_of(text.cbegin(), text.cend(), [](QChar c) { return c.unicode() >= 0x80; })) {
        text = text.normalized(QString::NormalizationForm_D);
        text.removeIf([](QChar c) { return c.unicode() >= 0x0300 && c.unicode() <= 0x036f; });
    }
    return text;
}

bool Glob::hasPattern(QStringView text)
{
    return text.contains('*') || text.contains('?') || (text.contains('[') && text.contains(']')) ||
           (text.contains('{') && text.contains('}') && (text.contains(',') || text.contains(u"..")));
}

Glob::Glob(const QString &pattern)
{
    if (pattern.size() > maxLength || pattern.contains(QChar::Null) || !expand(fold(pattern), 0))
        alternatives.clear();
}

bool Glob::expand(const QString &pattern, int depth)
{
    if (depth > maxDepth || alternatives.size() >= maxAlternatives)
        return false;
    // Record groups in opening order so an outer choice is expanded first.
    // Otherwise {a,{1..100}} would count "a" a hundred times.
    struct Group {
        qsizetype open, close;
        QList<qsizetype> commas;
    };
    QList<Group> groups;
    QList<qsizetype> stack;
    bool inClass = false;
    for (qsizetype i = 0; i < pattern.size(); ++i) {
        const auto c = pattern[i];
        if (c == '\\') {
            ++i;
            continue;
        }
        if (c == '[')
            inClass = true;
        if (c == ']')
            inClass = false;
        if (inClass)
            continue;
        if (c == '{') {
            stack.append(groups.size());
            groups.append({i, -1, {}});
        } else if (!stack.isEmpty() && c == ',') {
            groups[stack.last()].commas.append(i);
        } else if (!stack.isEmpty() && c == '}') {
            groups[stack.takeLast()].close = i;
        }
    }
    for (const auto &group : std::as_const(groups)) {
        if (group.close < 0) // Unfinished braces are literal while the query is edited.
            continue;
        auto start = group.open + 1;
        QStringList options;
        if (group.commas.isEmpty()) {
            options = sequence(QStringView(pattern).sliced(start, group.close - start));
            if (options.isEmpty())
                continue;
        } else {
            if (group.commas.size() >= maxAlternatives)
                return false;
            for (auto comma : group.commas) {
                options.append(pattern.sliced(start, comma - start));
                start = comma + 1;
            }
            options.append(pattern.sliced(start, group.close - start));
        }
        if (options.size() > maxAlternatives - alternatives.size())
            return false;
        for (const auto &choice : std::as_const(options))
            if (!expand(pattern.left(group.open) + choice + pattern.mid(group.close + 1), depth + 1))
                return false;
        return true;
    }
    const auto bytes = pattern.toUtf8();
    alternatives.append({bytes, bytes.split('/')});
    return true;
}

bool Glob::matches(const QString &value) const
{
    return matchesFolded(fold(value));
}

bool Glob::matchesFolded(const QString &value) const
{
    if (value.contains(QChar::Null))
        return false;
    return matchesFoldedUtf8(value.toUtf8().constData());
}

bool Glob::matchesFoldedUtf8(const char *name) const
{
    return std::any_of(alternatives.cbegin(), alternatives.cend(),
                       [&](const Alternative &alt) { return fnmatch(alt.pattern.constData(), name, 0) == 0; });
}

bool Glob::matchesPath(const QString &relativePath) const
{
    const auto path = fold(relativePath).toUtf8().split('/');
    return std::any_of(alternatives.cbegin(), alternatives.cend(),
                       [&](const Alternative &alt) { return pathMatch(alt.components, path); });
}
