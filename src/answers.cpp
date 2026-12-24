#include "answers.h"

#include <QDateTime>
#include <QFile>
#include <QHash>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimeZone>
#include <QUrl>
#include <sys/resource.h>

namespace
{
constexpr auto insensitive = QRegularExpression::CaseInsensitiveOption;

Result answer(const QString &text, const QString &label, const QString &icon, double score = 100)
{
    return {"answer:" + label + ":" + text, text, label, icon, "Answers", text, score, true};
}

Result link(const QString &name, const QString &subject, const QString &url, double score = 90)
{
    return {"web:" + url, name + "  ·  " + subject, QUrl(url).host(), "internet-web-browser", "Web", url, score, true};
}

QTimeZone zoneFor(QString name)
{
    if (name.isEmpty() || name.compare("local", Qt::CaseInsensitive) == 0) {
        const auto zone = QTimeZone::systemTimeZone();
        // Minimal systems can lack /etc/localtime even when libc knows the offset.
        return zone.isValid() ? zone : QTimeZone::fromSecondsAheadOfUtc(QDateTime::currentDateTime().offsetFromUtc());
    }
    // Only construct zones from Qt's list. Names can be cities, IANA IDs, or countries.
    static const QHash<QString, QByteArray> zones = [] {
        QHash<QString, QByteArray> result;
        for (const auto &id : QTimeZone::availableTimeZoneIds()) {
            const auto key = QString::fromUtf8(id).replace('_', ' ').toLower();
            result.insert(key, id);
            result.insert(key.section('/', -1), id);
        }
        for (const auto &locale :
             QLocale::matchingLocales(QLocale::AnyLanguage, QLocale::AnyScript, QLocale::AnyTerritory)) {
            auto key = QLocale::territoryToString(locale.territory()).toLower();
            if (!result.contains(key)) {
                const auto ids = QTimeZone::availableTimeZoneIds(locale.territory());
                if (ids.size() == 1)
                    result.insert(key, ids.first());
            }
        }
        result.insert("utc", "UTC");
        result.insert("gmt", "UTC");
        result.insert("japan", "Asia/Tokyo");
        result.insert("uk", "Europe/London");
        result.insert("india", "Asia/Kolkata");
        result.insert("new delhi", "Asia/Kolkata");
        result.insert("mumbai", "Asia/Kolkata");
        result.insert("china", "Asia/Shanghai");
        result.insert("beijing", "Asia/Shanghai");
        result.insert("sri lanka", "Asia/Colombo");
        result.insert("nyc", "America/New_York");
        result.insert("san francisco", "America/Los_Angeles");
        result.insert("pt", "America/Los_Angeles");
        result.insert("et", "America/New_York");
        result.insert("pst", "Etc/GMT+8");
        result.insert("pdt", "Etc/GMT+7");
        result.insert("est", "Etc/GMT+5");
        result.insert("edt", "Etc/GMT+4");
        result.insert("jst", "Asia/Tokyo");
        result.insert("aest", "Australia/Brisbane");
        result.insert("aedt", "Etc/GMT-11");
        return result;
    }();
    const auto id = zones.value(name.replace('_', ' ').toLower());
    return id.isEmpty() ? QTimeZone{} : QTimeZone(id);
}

QList<Result> clockResults(const QString &text)
{
    const auto today = QDate::currentDate();
    const auto local = QDateTime::currentDateTime();
    static const QRegularExpression day(R"(^(today|tomorrow|yesterday|date)$)", insensitive);
    static const QRegularExpression dateMath(R"(^(in )?(\d{1,5}) (day|week|month|year)s?( ago)?$)", insensitive);
    static const QRegularExpression until(R"(^days (until|since) (\d{4}-\d\d-\d\d)$)", insensitive);
    static const QRegularExpression clock(
        R"(^(?:(?:time|date|clock)(?: in| at)? (.+)|(.+?) (?:local )?time|now|time|clock|utc|gmt)$)", insensitive);
    static const QRegularExpression convert(R"(^(\d\d?)(?::(\d\d))? *(am|pm)?(?: (.+?))? (?:in|to) (.+)$)",
                                            insensitive);

    const auto key = text.toLower();
    QDate date;
    if (day.match(key).hasMatch()) {
        date = today.addDays(key == "tomorrow" ? 1 : key == "yesterday" ? -1 : 0);
    } else if (auto m = dateMath.match(key); m.hasMatch() && (m.hasCaptured(1) != m.hasCaptured(4))) {
        const int count = m.captured(2).toInt() * (m.hasCaptured(4) ? -1 : 1);
        const auto unit = m.captured(3);
        if (unit == "month")
            date = today.addMonths(count);
        else if (unit == "year")
            date = today.addYears(count);
        else
            date = today.addDays(count * (unit == "week" ? 7 : 1));
    } else if (auto m = until.match(key); m.hasMatch()) {
        const auto other = QDate::fromString(m.captured(2), Qt::ISODate);
        if (other.isValid()) {
            auto days = today.daysTo(other) * (m.captured(1) == "since" ? -1 : 1);
            return {answer(QString::number(days) + (qAbs(days) == 1 ? " day" : " days"), text, "view-calendar")};
        }
    }
    if (date.isValid())
        return {answer(QLocale().toString(date, QLocale::LongFormat), date.toString(Qt::ISODate), "view-calendar")};

    QString city;
    QDateTime instant = local;
    if (auto m = clock.match(text); m.hasMatch()) {
        city = m.captured(1) + m.captured(2);
        if (key == "utc" || key == "gmt")
            city = key;
    } else if (auto m = convert.match(key); m.hasMatch()) {
        int hour = m.captured(1).toInt();
        if (m.hasCaptured(3)) {
            if (hour < 1 || hour > 12)
                return {};
            hour = hour % 12 + (m.captured(3) == "pm" ? 12 : 0);
        }
        const auto source = zoneFor(m.captured(4));
        const QTime requested(hour, m.captured(2).toInt());
        if (!source.isValid() || !requested.isValid())
            return {};
        instant =
            QDateTime(local.toTimeZone(source).date(), requested, source, QDateTime::TransitionResolution::Reject);
        if (!instant.isValid())
            return {};
        city = m.captured(5);
    } else {
        return {};
    }
    const auto zone = zoneFor(city);
    if (!zone.isValid())
        return {};
    const auto target = instant.toTimeZone(zone);
    const auto subtitle = QString::fromUtf8(zone.id()).replace('_', ' ') + "  ·  " +
                          QLocale().toString(target.date(), QLocale::LongFormat);
    if (key.startsWith("date "))
        return {answer(QLocale().toString(target.date(), QLocale::LongFormat), city, "view-calendar")};
    return {answer(target.toString("HH:mm:ss t"), subtitle, "clock")};
}

// Seek over the sorted WordNet and MyThes indexes instead of loading tens
// of megabytes up front. A MyThes heading is followed by its sense rows.
QByteArray findEntry(QFile &file, const QByteArray &needle, char separator)
{
    qint64 low = file.pos(), high = file.size();
    while (low < high) {
        const qint64 mid = high - low > 2048 ? (low + high) / 2 : low;
        if (!file.seek(mid > low ? mid - 1 : mid))
            return {};
        if (mid > low)
            file.readLine(16384);
        auto row = file.readLine(16384);
        if (separator == '|') {
            while (row.startsWith('('))
                row = file.readLine(16384);
        }
        const auto key = row.first(qMax(qsizetype(0), row.indexOf(separator)));
        if (key == needle)
            return row.trimmed();
        if (row.isEmpty() || key > needle)
            high = mid;
        else
            low = file.pos();
    }
    return {};
}

Result definition(QString subject)
{
    const auto needle = subject.toLower().replace(' ', '_').toUtf8();
    const QString data = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    const QStringList paths{data + "/ray/wordnet/", "/usr/share/wordnet/"};
    for (const auto &path : paths) {
        for (const auto *part : {"noun", "verb", "adj", "adv"}) {
            QFile index(path + "index." + part);
            if (!index.open(QIODevice::ReadOnly))
                break;
            const auto fields = findEntry(index, needle, ' ').split(' ');
            // The first (most frequent) synset offset follows a variable-size
            // list of pointers, the sense count and the tagged sense count.
            if (fields.size() < 7)
                continue;
            bool ok = false;
            const auto count = fields.at(3).toUInt(&ok);
            if (!ok || count >= fields.size() - 6)
                continue;
            const auto offset = fields.at(6 + count).toLongLong(&ok);
            QFile dataFile(path + "data." + part);
            if (!ok || !dataFile.open(QIODevice::ReadOnly) || !dataFile.seek(offset))
                continue;
            const auto line = QString::fromUtf8(dataFile.readLine(16384));
            const auto meaning = line.section('|', 1).section("; \"", 0, 0).trimmed();
            if (!meaning.isEmpty())
                return answer(meaning, subject + "  ·  " + part + "  ·  WordNet", "accessories-dictionary");
        }
    }
    return {};
}

QString synonyms(const QString &word)
{
    for (const auto *path : {"/usr/share/mythes/th_en_US_v2.dat", "/usr/share/texstudio/th_en_US_v2.dat"}) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            continue;
        file.readLine(100);
        auto heading = findEntry(file, word.toLower().toUtf8(), '|');
        int senses = heading.split('|').value(1).toInt();
        QStringList words;
        for (int i = 0; i < qMin(senses, 16) && words.size() < 5; ++i) {
            const auto row = QString::fromUtf8(file.readLine(16384)).trimmed().split('|');
            for (const auto &term : row) {
                if (!term.isEmpty() && !term.contains('(') && !words.contains(term))
                    words.append(term);
            }
        }
        if (!words.isEmpty())
            return words.mid(0, 5).join(", ");
    }
    return {};
}

const QRegularExpression &webCommand()
{
    static const QRegularExpression command(
        R"(^(define|definition of|synonyms for|dictionary|translate|maps?|directions to|wiki|wikipedia|weather|forecast|stocks?|price of|flight|scores?|sports|movies?|showtimes|news|youtube|images|search|google|duckduckgo|amazon|github) (.+)$)",
        insensitive);
    return command;
}

QList<Result> webResults(const QString &text)
{
    // Build links without connecting. Activation belongs to the launcher.
    static const QRegularExpression suffix(R"(^(.+) (weather|forecast|stocks?|scores?|showtimes|news|flights?)$)",
                                           insensitive);
    static const QRegularExpression standalone(R"(^(weather|forecast|stocks|sports|news|showtimes|flights)$)",
                                               insensitive);
    static const QRegularExpression flight(R"(^[A-Z]{2} ?\d{1,4}$)", insensitive);
    static const QRegularExpression stock(R"(^\$[a-zA-Z]{1,5}$)");
    static const QRegularExpression word(R"(^[a-zA-Z-]{3,48}$)");
    const auto match = webCommand().match(text);
    auto name = match.captured(1).toLower();
    auto subject = match.captured(2);
    if (!match.hasMatch()) {
        if (auto m = suffix.match(text); m.hasMatch()) {
            name = m.captured(2).toLower();
            subject = m.captured(1);
        } else if (standalone.match(text).hasMatch()) {
            return {link("Search", text, "https://www.google.com/search?q=" + text, 65)};
        } else if (flight.match(text).hasMatch()) {
            name = "flight";
            subject = text;
        } else if (stock.match(text).hasMatch()) {
            name = "stock";
            subject = text.mid(1);
        } else if (word.match(text).hasMatch()) {
            name = "define";
            subject = text;
        } else {
            return {};
        }
    }

    const auto encoded = QString::fromLatin1(QUrl::toPercentEncoding(subject));
    if (name == "define" || name == "definition of" || name == "dictionary" || name == "synonyms for") {
        QList<Result> results;
        auto meaning = definition(subject);
        if (!meaning.title.isEmpty()) {
            meaning.score = !match.hasMatch() ? 28 : (name == "synonyms for" ? 91 : 98);
            results.append(meaning);
        }
        if (match.hasMatch() || results.isEmpty()) {
            auto related = synonyms(subject);
            if (!related.isEmpty())
                results.append(
                    answer(related, "Thesaurus  ·  " + subject, "accessories-dictionary", match.hasMatch() ? 92 : 26));
        }
        results.append(link("Look up " + subject, "Wiktionary", "https://en.wiktionary.org/wiki/" + encoded,
                            match.hasMatch() ? 90 : 10));
        // Plain words get dictionary suggestions even without a lookup command.
        for (auto &row : results)
            row.directMatch = match.hasMatch();
        return results;
    }
    if (name == "wiki" || name == "wikipedia")
        return {link("Wikipedia", subject, "https://en.wikipedia.org/w/index.php?search=" + encoded)};
    if (name == "translate") {
        const auto split = subject.lastIndexOf(" to ", -1, Qt::CaseInsensitive);
        auto target = split < 0 ? "en" : subject.mid(split + 4).toLower();
        for (const auto &locale :
             QLocale::matchingLocales(QLocale::AnyLanguage, QLocale::AnyScript, QLocale::AnyTerritory)) {
            const auto language = locale.language();
            const auto code = QLocale::languageToCode(language);
            if (code == target || QLocale::languageToString(language).toLower() == target) {
                const auto phrase = split < 0 ? subject : subject.left(split);
                return {link("Translate", subject,
                             "https://translate.google.com/?sl=auto&tl=" + code +
                                 "&op=translate&text=" + QString::fromLatin1(QUrl::toPercentEncoding(phrase)))};
            }
        }
    }
    if (name == "map" || name == "maps")
        return {link("Map", subject, "https://www.google.com/maps/search/?api=1&query=" + encoded)};
    if (name == "directions to")
        return {link("Directions", subject, "https://www.google.com/maps/dir/?api=1&destination=" + encoded)};
    if (name == "youtube")
        return {link("YouTube", subject, "https://www.youtube.com/results?search_query=" + encoded)};
    if (name == "images")
        return {link("Images", subject, "https://www.google.com/search?tbm=isch&q=" + encoded)};
    if (name == "duckduckgo")
        return {link("DuckDuckGo", subject, "https://duckduckgo.com/?q=" + encoded)};
    if (name == "amazon")
        return {link("Amazon", subject, "https://www.amazon.com/s?k=" + encoded)};
    if (name == "github")
        return {link("GitHub", subject, "https://github.com/search?q=" + encoded)};
    if (name == "search" || name == "google")
        return {link("Google", subject, "https://www.google.com/search?q=" + encoded)};

    const auto query = QString::fromLatin1(QUrl::toPercentEncoding(name + " " + subject));
    name[0] = name[0].toUpper();
    return {link(name, subject, "https://www.google.com/search?q=" + query)};
}

struct Unit {
    QString name;
    QString target;
    bool currency = false;
};

Unit unitFor(QString name)
{
    // Conversions are built from canonical unit names. qalc otherwise interprets
    // unrecognised words (including "in") as products of individual symbols.
    static const QHash<QString, Unit> units = [] {
        QHash<QString, Unit> map;
        const auto add = [&map](const QString &metric, const QString &other, const QString &list) {
            for (const auto &group : list.split(' ')) {
                auto aliases = group.split('|');
                auto canonical = aliases.first();
                for (const auto &alias : aliases)
                    map.insert(alias.toLower(), {canonical, canonical == metric ? other : metric});
            }
        };
        add("m", "ft",
            "mm|millimeter|millimetre cm|centimeter|centimetre m|meter|metre km|kilometer|kilometre "
            "in|inch|inches ft|foot|feet yd|yard mi|mile nmi");
        add("m^2", "ft^2", "m^2|m²|sqm km^2|km²|sqkm ft^2|ft²|sqft ha|hectare acre");
        add("kg", "lb", "mg|milligram g|gram kg|kilogram|kilo t|tonne lb|pound oz|ounce stone|st");
        add("L", "gal", "L|liter|litre mL|milliliter|millilitre cup tsp|teaspoon tbsp|tablespoon gal|gallon pint floz");
        add("°C", "°F", "°C|c|celsius °F|f|fahrenheit K|kelvin");
        add("km/h", "mph", "km/h|kph|kmh mph|mi/h m/s knot");
        add("s", "min", "ms|millisecond s|sec|second min|minute h|hr|hour day week month year");
        add("J", "kcal", "J|joule kJ|kilojoule cal|calorie kcal kWh");
        add("kPa", "psi", "Pa|pascal kPa bar atm psi");
        add("rad", "°", "rad|radian °|deg|degree");
        add("B", "bit",
            "bit B|byte kB|kilobyte MB|megabyte GB|gigabyte TB|terabyte KiB MiB GiB TiB "
            "kbit Mbit Gbit Tbit");
        add("MB/s", "Mbit/s", "kB/s MB/s GB/s kbit/s|kbps Mbit/s|mbps Gbit/s|gbps");
        for (const auto &locale :
             QLocale::matchingLocales(QLocale::AnyLanguage, QLocale::AnyScript, QLocale::AnyTerritory)) {
            const QString iso = locale.currencySymbol(QLocale::CurrencyIsoCode);
            if (iso.size() == 3 && !map.contains(iso.toLower()))
                map.insert(iso.toLower(), {iso, {}, true});
        }
        for (const auto &group : QString("USD|$|dollar EUR|€|euro GBP|£|sterling JPY|¥|yen INR|₹|rupee "
                                         "NOK|krone|kroner CNY|yuan|rmb AUD|a$ CAD|c$")
                                     .split(' ')) {
            for (const auto &alias : group.split('|'))
                map.insert(alias.toLower(), {group.section('|', 0, 0), {}, true});
        }
        return map;
    }();
    name = name.toLower();
    if (!units.contains(name) && name.endsWith('s'))
        name.chop(1);
    return units.value(name);
}

struct Calculation {
    QString expression;
    QString label;
    bool units = false;
};

QString ratesLabel()
{
    static const QString label = []() -> QString {
        static const QRegularExpression date(R"(['"](\d{4}-\d\d-\d\d)['"])");
        QFile ecb("/usr/share/qalculate/eurofxref-daily.xml");
        QFile rates("/usr/share/qalculate/rates.json");
        if (ecb.open(QIODevice::ReadOnly) && rates.open(QIODevice::ReadOnly)) {
            const auto first = date.match(QString::fromUtf8(ecb.read(1024))).captured(1);
            const auto second = date.match(QString::fromUtf8(rates.read(256))).captured(1);
            if (!first.isEmpty() && first == second)
                return "Offline rate from " + first;
        }
        return "Offline exchange rate, may be out of date";
    }();
    return label;
}

Calculation conversion(const QString &text)
{
    static const QRegularExpression format(
        R"(^(?:convert )?([a-z]*[$€£¥₹]|[a-z]{3})? *([-+]?(?:\d*\.?\d+)) *([a-z°²^/2$€£¥₹]*)(?: (?:to|in|as|->) ([a-z°²^/2$€£¥₹]+))?$)",
        insensitive);
    auto m = format.match(text);
    if (!m.hasMatch() || (m.hasCaptured(1) && !m.captured(3).isEmpty()))
        return {};
    const auto from = unitFor(m.captured(1) + m.captured(3));
    if (from.name.isEmpty())
        return {};
    QString target = m.captured(4);
    if (target.isEmpty()) {
        if (from.currency) {
            auto local = QLocale::system().currencySymbol(QLocale::CurrencyIsoCode);
            if (QTimeZone::systemTimeZoneId().startsWith("Australia/"))
                local = "AUD";
            target = (local.isEmpty() || from.name == local) ? (from.name == "USD" ? "EUR" : "USD") : local;
        } else {
            target = from.target;
        }
    }
    const auto to = unitFor(target);
    if (to.name.isEmpty() || to.name == from.name || to.currency != from.currency)
        return {};
    // Both units must belong to the same dimension. Targets point at the
    // dimension's preferred unit except for that preferred unit itself.
    if (!from.currency && from.target != to.target && from.target != to.name && to.target != from.name)
        return {};

    QString label = from.name + " → " + to.name;
    if (from.currency)
        label += "  ·  " + ratesLabel();
    // '-' on the target disables mixed results, e.g. feet plus inches.
    return {m.captured(2) + " " + from.name + " to -" + to.name, label, true};
}

Calculation calculate(QString text)
{
    if (text.size() < 2 || text.size() > 256)
        return {};
    const bool explicitMath = text.startsWith('=');
    if (explicitMath)
        text = text.mid(1).trimmed();
    text.replace("−", "-").replace("×", "*").replace("÷", "/").replace("π", "pi").replace("**", "^");
    if (auto result = conversion(text); !result.expression.isEmpty())
        return result;

    static const QRegularExpression percent(R"(% *of )", insensitive);
    static const QRegularExpression times(R"((?<=\d) *[xX] *(?=\d))");
    static const QRegularExpression root(R"(√ *(\d*\.?\d+))");
    static const QRegularExpression plain(R"(^[-+]?\d*\.?\d+$)");
    static const QRegularExpression token(
        R"((?:\d*\.?\d+(?:[eE][+-]?\d+)?|(?:abs|sqrt|cbrt|exp|sin|cos|tan|asin|acos|atan|sinh|cosh|tanh|ln|log|log10|log2|pow|round|floor|ceil|min|max|mod|gcd|lcm)(?=\()|pi|e|[ ()+*/^!,%°²³-]))");
    text.replace(percent, "% * ").replace(times, "*").replace(root, "sqrt(\\1)").replace("√(", "sqrt(");
    if (text.isEmpty() || (!explicitMath && plain.match(text).hasMatch()))
        return {};
    // No shell, no qalc commands, no assignment syntax, no strings and no
    // arbitrary functions (qalc also ships functions with file/process I/O).
    int depth = 0;
    bool operandNeeded = true;
    bool previousNumber = false;
    bool hasNumber = false;
    for (qsizetype pos = 0; pos < text.size();) {
        const auto m =
            token.match(text, pos, QRegularExpression::NormalMatch, QRegularExpression::AnchorAtOffsetMatchOption);
        if (!m.hasMatch())
            return {};
        const auto ch = text[pos];
        pos = m.capturedEnd();
        if (ch == ' ')
            continue;
        const bool number = ch.isDigit() || ch == '.';
        if (number && previousNumber)
            return {};
        previousNumber = number;
        hasNumber |= number;
        if (ch == '(') {
            if (++depth > 16)
                return {};
            operandNeeded = true;
        } else if (ch == '+' || ch == '-') {
            operandNeeded = true;
        } else if (QStringLiteral("*/^,").contains(ch)) {
            if (operandNeeded || (ch == ',' && !depth))
                return {};
            operandNeeded = true;
        } else if (QStringLiteral(")!%°²³").contains(ch)) {
            if (operandNeeded || (ch == ')' && --depth < 0))
                return {};
        } else {
            operandNeeded = false;
        }
    }
    static const QRegularExpression letters("^[a-z]+$");
    if (depth || operandNeeded || (!explicitMath && !hasNumber && text != "pi" && letters.match(text).hasMatch()))
        return {};
    return {"(" + text + ")", "Calculator", text.contains("°")};
}
} // namespace

Answers::Answers(QObject *parent) : QObject(parent)
{
    // Use built-in definitions and packaged rates only, with no access to the
    // user's calculator history, custom functions or config.
    QProcessEnvironment env;
    env.insert("HOME", "/dev/null");
    env.insert("LC_ALL", "C.UTF-8");
    calculator.setProcessEnvironment(env);
    calculator.setStandardInputFile(QProcess::nullDevice());
    calculator.setStandardErrorFile(QProcess::nullDevice());
    calculator.setWorkingDirectory("/");
    calculator.setChildProcessModifier([] {
        constexpr rlim_t memory = 192 * 1024 * 1024;
        const rlimit asLimit{memory, memory}, cpuLimit{1, 1}, noCore{0, 0};
        setrlimit(RLIMIT_AS, &asLimit);
        setrlimit(RLIMIT_CPU, &cpuLimit);
        setrlimit(RLIMIT_CORE, &noCore);
    });
    deadline.setSingleShot(true);
    debounce.setSingleShot(true);
    connect(&debounce, &QTimer::timeout, this, [this] {
        if (calculator.state() != QProcess::NotRunning) {
            debounce.start(5); // The superseded calculation hasn't exited yet.
            return;
        }
        running = true;
        deadline.start(600);
        calculator.start("/usr/bin/qalc", arguments, QIODevice::ReadOnly);
    });
    connect(&deadline, &QTimer::timeout, &calculator, &QProcess::kill);
    connect(&calculator, &QProcess::finished, this,
            [this](int code, QProcess::ExitStatus status) { finish(code == 0 && status == QProcess::NormalExit); });
    connect(&calculator, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finish(false);
    });
}

Answers::~Answers()
{
    running = false;
    if (calculator.state() != QProcess::NotRunning) {
        calculator.kill();
        calculator.waitForFinished(500);
    }
}

void Answers::finish(bool success)
{
    if (!running)
        return;
    running = false;
    deadline.stop();
    auto value = QString::fromUtf8(calculator.readAllStandardOutput()).trimmed().replace("−", "-");
    QList<Result> results;
    static const QRegularExpression numeric(R"(^(?:-?(?:[0-9]+(?:\.[0-9]+)?(?:E[+-]?[0-9]+)?i?|i))$)");
    if (success && !value.isEmpty() && value.size() < 256 && !value.contains('\n') &&
        (label != "Calculator" || numeric.match(value).hasMatch()))
        results.append(answer(value, label, "accessories-calculator"));
    Q_EMIT ready(current, results);
}

bool Answers::isExplicitQuery(const QString &text)
{
    const auto query = text.simplified();
    return query.startsWith('=') || webCommand().match(query).hasMatch() || !calculate(query).expression.isEmpty();
}

void Answers::search(const QString &text, quint64 generation)
{
    current = generation;
    debounce.stop();
    if (running) {
        running = false;
        calculator.kill();
    }
    const auto query = text.simplified();
    if (query.isEmpty() || query.size() > 1024) {
        Q_EMIT ready(current, {});
        return;
    }
    if (auto clock = clockResults(query); !clock.isEmpty()) {
        Q_EMIT ready(current, clock);
        return;
    }
    const auto calc = calculate(query);
    if (calc.expression.isEmpty()) {
        Q_EMIT ready(current, webResults(query));
        return;
    }
    label = calc.label;
    arguments = {"-defaults", "-s",     "upxrates 0", "-s",  "precision 12", "-s", "zeroes off",
                 "-s",        "exp 23", "-m",         "250", "-t",           "-u8"};
    arguments << "-novariables" << "-nofunctions" << "-nodatasets";
    if (!calc.units)
        arguments << "-nounits" << "-nocurrencies";
    // An expression beginning with "-e" must never be parsed as a CLI option.
    arguments << (" " + calc.expression);
    debounce.start(8);
}
