/*
ExteraOcean Desktop: our own switches, stored in tdata/exteraocean.ini
(next to the app's other data, so each data folder has its own).
*/
#pragma once

#include "settings.h"

#include <QtCore/QSettings>

namespace Oceangram::Config {

[[nodiscard]] inline QString Path() {
	return cWorkingDir() + u"tdata/exteraocean.ini"_q;
}

[[nodiscard]] inline bool Bool(const QString &key, bool fallback) {
	return QSettings(Path(), QSettings::IniFormat).value(
		key,
		fallback).toBool();
}

inline void SetBool(const QString &key, bool value) {
	auto settings = QSettings(Path(), QSettings::IniFormat);
	settings.setValue(key, value);
	settings.sync();
}

} // namespace Oceangram::Config
