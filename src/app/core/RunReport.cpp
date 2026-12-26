#include "core/RunReport.hpp"

#include <QBuffer>
#include <QLocale>

#include <cmath>

namespace
{
// Prints on white paper as it looks on screen.
constexpr const char* STYLE = R"(
body{margin:0 auto;max-width:960px;padding:40px 24px;font:16px/1.5 "Atkinson Hyperlegible Next","Segoe UI",system-ui,sans-serif;color:#15191c;background:#fff}
h1{font-size:32px;line-height:1.1;margin:0 0 6px}h2{font-size:20px;margin:36px 0 10px}p{margin:0 0 10px}
table{border-collapse:collapse;width:100%;font-variant-numeric:tabular-nums}
th,td{padding:7px 10px;border-bottom:1px solid #ccd1d0;text-align:right}td{white-space:nowrap}.facts td{white-space:normal}th{font-weight:700}
th:first-child,.facts td{text-align:left}.facts th{text-align:left!important;width:34%;font-weight:400;color:#4d5659}
figure{margin:0 0 24px;break-inside:avoid}figcaption{font-weight:700;margin-bottom:6px}img{max-width:100%;height:auto;border:1px solid #ccd1d0}
pre{font:13px/1.55 "Atkinson Hyperlegible Mono",Consolas,monospace;background:#eef0ef;padding:16px;white-space:pre-wrap;overflow-wrap:anywhere}
.wide{font-size:12px}.wide th,.wide td{padding:6px 4px}
.warn{border-left:5px solid #b3125f;padding:8px 14px;background:#f7e3ec}
@media print{body{padding:0;max-width:none}h2{break-after:avoid}tr{break-inside:avoid}}
)";

QString row(const char* cell, const QStringList& texts)
{
    QString out = "<tr>";
    for (qsizetype k = 0; k < texts.size(); ++k)
    {
        const QString tag = k == 0 ? QString("th") : QString(cell);
        out += "<" + tag + ">" + texts[k].toHtmlEscaped() + "</" + tag + ">";
    }
    return out + "</tr>\n";
}

QString picture(const QImage& image)
{
    QByteArray bytes;
    QBuffer    buffer(&bytes);
    buffer.open(QIODevice::WriteOnly);
    image.save(&buffer, "PNG");
    // The size on a screen without scaling; the pixels beyond it make the print sharper.
    const QSizeF size = image.deviceIndependentSize();
    return QString("<img width=\"%1\" height=\"%2\" alt=\"\" src=\"data:image/png;base64,")
               .arg(qRound(size.width()))
               .arg(qRound(size.height()))
           + QString::fromLatin1(bytes.toBase64()) + "\">";
}

/// Four digits, and large numbers written out: 1,000,000 and not 1e+06.
QString number(double value)
{
    if (value < 1000.0 || value >= 1e9)
        return QString::number(value, 'g', 4);
    const double unit = std::pow(10.0, std::floor(std::log10(value)) - 3.0);
    return QLocale(QLocale::English).toString(std::round(value / unit) * unit, 'f', 0);
}

QString duration(qint64 milliseconds)
{
    const qint64 seconds = milliseconds / 1000;
    if (seconds < 60)
        return QString("%1 s").arg(static_cast<double>(milliseconds) / 1000.0, 0, 'f', 1);
    if (seconds < 3600)
        return QString("%1 min %2 s").arg(seconds / 60).arg(seconds % 60);
    return QString("%1 h %2 min").arg(seconds / 3600).arg(seconds / 60 % 60);
}
}  // namespace

std::vector<std::pair<QString, QString>> reportFacts(const RunRecord& run)
{
    std::vector<std::pair<QString, QString>> facts;
    facts.emplace_back("Mesh", run.mesh.contains("cells") ? run.mesh : run.mesh + " cells");
    facts.emplace_back("Convection scheme", run.scheme);
    if (run.snapshot)
    {
        const FlowSnapshot& last = *run.snapshot;
        if (last.speed > 0.0 && last.nu > 0.0)
            facts.emplace_back("Reynolds number",
                               QString("%1, with %2 m/s and %3 m")
                                   .arg(number(last.speed * last.size / last.nu))
                                   .arg(last.speed, 0, 'g', 4)
                                   .arg(last.size, 0, 'g', 4));
        if (last.rayleigh > 0.0)
            facts.emplace_back("Rayleigh number", number(last.rayleigh));
        facts.emplace_back("Velocity residual",
                           QString::number(last.velocityResidual, 'e', 1));
        facts.emplace_back("Continuity residual",
                           QString::number(last.continuityResidual, 'e', 1));
        if (last.yPlus > 0.0)
            facts.emplace_back("Largest y+ at the walls", QString::number(last.yPlus, 'g', 2));
    }
    facts.emplace_back("Steps", QString::number(run.steps));
    facts.emplace_back("Computing time", duration(run.milliseconds));
    if (!run.error.isEmpty())
        facts.emplace_back("RMS difference from the reference", run.error);
    return facts;
}

QString reportPage(const RunReport& report)
{
    const QString title = report.caseName.toHtmlEscaped();
    QString page = "<!doctype html>\n<html lang=\"en\">\n<head>\n<meta charset=\"utf-8\">\n"
                   "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">\n"
                   "<title>" + title + "</title>\n<style>" + STYLE + "</style>\n</head>\n<body>\n";
    page += "<h1>" + title + "</h1>\n<p>LG-Flow " + report.version.toHtmlEscaped() + ", "
            + QLocale(QLocale::English).toString(report.when, "d MMMM yyyy, HH:mm") + ". "
            + report.state.toHtmlEscaped() + ".</p>\n";
    if (report.state != "Converged")
        page += "<p class=\"warn\">This run did not converge, so the numbers below may still "
                "change with more steps.</p>\n";

    page += "<h2>Run</h2>\n<table class=\"facts\">\n";
    for (const auto& [name, value] : report.facts)
        page += row("td", {name, value});
    page += "</table>\n<h2>Results</h2>\n";
    for (const auto& [caption, image] : report.pictures)
        if (!image.isNull())
            page += "<figure><figcaption>" + caption.toHtmlEscaped() + "</figcaption>"
                    + picture(image) + "</figure>\n";

    if (report.forces.size() > 1)
    {
        // Three directions and the heat only fit on paper in smaller type.
        const bool wide = report.forces.front().size() > 8;
        page += QString("<h2>Forces on the walls</h2>\n<table%1>\n")
                    .arg(wide ? " class=\"wide\"" : "")
                + row("th", report.forces.front());
        for (std::size_t k = 1; k < report.forces.size(); ++k)
            page += row("td", report.forces[k]);
        page += "</table>\n";
    }
    page += "<h2>Case file</h2>\n<p>Save this as a .lgflow file to repeat the run. A mesh or an "
            "outline it names has to lie beside it.</p>\n<pre>"
            + report.settings.trimmed().toHtmlEscaped() + "</pre>\n</body>\n</html>\n";
    return page;
}
