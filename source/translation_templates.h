#pragma once

#include <QtCore/QHash>
#include <QtCore/QRegularExpression>
#include <QtCore/QString>
#include <QtCore/QVector>

// Anchored, reviewed sentence templates, not substring replacement. Index by
// literal prefix and refuse ambiguous matches. Names captured from the host
// remain unchanged; this catalog is built once, outside paint callbacks.
namespace DazStudio6Templates {
class Catalog {
    struct Segment {
        QString literal;
        int capture;
    };
    struct Entry {
        QRegularExpression pattern;
        QVector<Segment> segments;
        QString tail;
    };
    QHash<QString, QVector<Entry>> buckets_;
    QVector<qsizetype> prefixLengths_;
public:
    void clear() { buckets_.clear(); prefixLengths_.clear(); }
    void add(const QString& source, const QString& target) {
        static const QRegularExpression slot(QStringLiteral("%[1-9][0-9]?(?![0-9])"));
        static const QRegularExpression allowed(QStringLiteral(
            "^(?:When |Show |Select |Would you like |Are you sure |Unable to |"
            "Could not |Cannot |A |An |At least |The |This |Load |Save |"
            "Loading |Saving |Create |Creates |Delete |Remove |Please |"
            "Error |File |File: |Script |Participate |Locate |Choose |"
            "Not enough |Filter Weights |Restore |Undock |Open in )"));
        if (source.size() > 1024 || source.contains(QLatin1Char('<')) ||
            source.contains(QLatin1Char('>')) || source.contains(QLatin1Char('\n')) ||
            !allowed.match(source).hasMatch()) return;
        auto matches = slot.globalMatch(source);
        if (!matches.hasNext()) return;
        const auto first = matches.peekNext();
        if (first.capturedStart() < 8) return;
        Entry entry;
        QHash<QString, int> captures;
        QHash<QString, int> sourceCounts;
        QString pattern = QStringLiteral("(*LIMIT_MATCH=10000)(*LIMIT_DEPTH=100)\\A");
        qsizetype offset = 0;
        qsizetype literalCount = 0;
        int groups = 0;
        while (matches.hasNext()) {
            const auto match = matches.next();
            const QString literal = source.mid(offset, match.capturedStart() - offset);
            // Adjacent variable fields cannot be separated reliably.
            if (offset && literal.isEmpty()) return;
            literalCount += literal.size();
            pattern += QRegularExpression::escape(literal);
            const QString token = match.captured();
            ++sourceCounts[token];
            if (!captures.contains(token)) {
                if (++groups > 4) return;
                captures.insert(token, groups);
                pattern += QStringLiteral("([^\\r\\n<>]{1,256}?)");
            } else {
                pattern += QStringLiteral("\\g{%1}").arg(captures.value(token));
            }
            offset = match.capturedEnd();
        }
        const QString tail = source.mid(offset);
        literalCount += tail.size();
        if (literalCount < 18) return;
        pattern += QRegularExpression::escape(tail) + QStringLiteral("\\z");
        QHash<QString, int> targetCounts;
        offset = 0;
        auto targetSlots = slot.globalMatch(target);
        while (targetSlots.hasNext()) {
            const auto token = targetSlots.next();
            ++targetCounts[token.captured()];
            if (!captures.contains(token.captured())) return;
            entry.segments.append({target.mid(offset, token.capturedStart() - offset),
                                   captures.value(token.captured())});
            offset = token.capturedEnd();
        }
        // A malformed override must not silently drop or duplicate host names.
        if (sourceCounts != targetCounts) return;
        entry.tail = target.mid(offset);
        entry.pattern = QRegularExpression(pattern);
        if (!entry.pattern.isValid()) return;
        const QString prefix = source.left(first.capturedStart());
        buckets_[prefix].append(entry);
        if (!prefixLengths_.contains(prefix.size())) prefixLengths_.append(prefix.size());
    }
    QString translate(const QString& text) const {
        if (text.size() > 2048) return {};
        QString result;
        int candidates = 0;
        // Index the complete literal prefix. Many unrelated "Would you..."
        // entries no longer disable each other. Regex work remains bounded;
        // prefix lengths themselves are bounded by the 1024-character limit.
        for (qsizetype length : prefixLengths_) {
            if (length > text.size()) continue;
            const auto bucket = buckets_.constFind(text.left(length));
            if (bucket == buckets_.cend()) continue;
            candidates += static_cast<int>(bucket->size());
            if (candidates > 32) return {};
            for (const Entry& entry : *bucket) {
                const auto match = entry.pattern.match(text);
                if (!match.hasMatch()) continue;
                QString candidate;
                for (const auto& segment : entry.segments) {
                    candidate += segment.literal;
                    candidate += match.captured(segment.capture);
                }
                candidate += entry.tail;
                if (!result.isEmpty() && candidate != result) return {};
                result = candidate;
            }
        }
        return result;
    }
};
}
