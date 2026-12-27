// Что сейчас идёт на канале YouTube: берётся с открытой страницы «…/live», без входа и ключей.
// Находятся только открытые эфиры (не «по ссылке» и не приватные).
#pragma once
#include <QRegularExpression>
#include <QString>

inline QString youtubeUnescape(QString text)
{
	// &amp; — последним, чтобы не раскрыть дважды.
	return text.replace("&quot;", "\"").replace("&#39;", "'").replace("&lt;", "<").replace("&gt;", ">").replace("&amp;", "&");
}

// false — эфир сейчас не идёт. upcoming: подходит и запланированная трансляция (для проверки до старта).
inline bool youtubeParseLive(const QString &html, QString &id, QString &title, bool upcoming = false)
{
	static const QRegularExpression video(
		"<link rel=\"canonical\" href=\"https://www\\.youtube\\.com/watch\\?v=([A-Za-z0-9_-]{11})\">");
	static const QRegularExpression name("<meta (?:name=\"title\"|property=\"og:title\") content=\"([^\"]*)\"");
	const auto v = video.match(html);
	const auto n = name.match(html);
	if (!v.hasMatch() || !n.hasMatch() ||
	    !(html.contains("\"isLiveNow\":true") || (upcoming && html.contains("\"isUpcoming\":true"))))
		return false;
	id = v.captured(1);
	title = youtubeUnescape(n.captured(1)).trimmed();
	return !title.isEmpty();
}
