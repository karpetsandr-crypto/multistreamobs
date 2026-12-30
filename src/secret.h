// Ключи и токены лежат на диске зашифрованными средствами Windows (DPAPI):
// открыть их может только тот же пользователь на том же компьютере.
#pragma once
#include <QByteArray>
#include <QString>

#ifdef _WIN32
#include <windows.h>
#include <wincrypt.h>
#endif

inline QByteArray dpapi(const QByteArray &data, bool encrypt)
{
#ifdef _WIN32
	DATA_BLOB in{(DWORD)data.size(), (BYTE *)data.data()}, out{};
	const BOOL ok = encrypt ? CryptProtectData(&in, nullptr, nullptr, nullptr, nullptr, 0, &out)
				: CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr, 0, &out);
	if (!ok)
		return {};
	const QByteArray result((const char *)out.pbData, (qsizetype)out.cbData);
	LocalFree(out.pbData);
	return result;
#else
	(void)encrypt;
	return data;
#endif
}

inline bool isSealed(const QString &value)
{
	return value.startsWith("dpapi:");
}

inline QString sealSecret(const QString &value)
{
	if (value.isEmpty())
		return value;
	const QByteArray sealed = dpapi(value.toUtf8(), true);
	return sealed.isEmpty() ? value : "dpapi:" + QString::fromLatin1(sealed.toBase64());
}

// Значения из прошлых версий записаны открыто и читаются как есть.
inline QString openSecret(const QString &stored)
{
	if (!isSealed(stored))
		return stored;
	return QString::fromUtf8(dpapi(QByteArray::fromBase64(stored.mid(6).toLatin1()), false));
}
