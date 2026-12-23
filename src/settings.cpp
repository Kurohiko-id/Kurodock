/*
Kuro Dock
Copyright (C) 2026 Kurohiko

This program is free software; you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation; either version 2 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License along
with this program. If not, see <https://www.gnu.org/licenses/>
*/

#include "kuro.hpp"
#include "plugin-support.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QJsonDocument>
#include <QListWidget>
#include <QCoreApplication>
#include <QPointer>
#include <QPushButton>
#include <QRadioButton>
#include <QSlider>
#include <QVBoxLayout>
#include <QVersionNumber>

#include <algorithm>
#include <thread>

#define NOMINMAX
#include <windows.h>
#include <winhttp.h>

namespace {

// GET over HTTPS; the body on status 200, else empty. Blocking: call it off the
// UI thread. WinHTTP, not QNetworkAccessManager: the Qt that OBS ships has no
// TLS backend, so Qt cannot open https:// URLs.
QByteArray httpsGet(const wchar_t *host, const wchar_t *path)
{
	QByteArray body;
	HINTERNET session = WinHttpOpen(L"Kurodock", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME,
					WINHTTP_NO_PROXY_BYPASS, 0); // GitHub requires a User-Agent
	HINTERNET connection = session ? WinHttpConnect(session, host, INTERNET_DEFAULT_HTTPS_PORT, 0) : nullptr;
	HINTERNET request = connection ? WinHttpOpenRequest(connection, L"GET", path, nullptr, WINHTTP_NO_REFERER,
							   WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
				       : nullptr;
	DWORD status = 0, size = sizeof(status);
	if (request && WinHttpSetTimeouts(request, 10000, 10000, 10000, 10000) &&
	    WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
	    WinHttpReceiveResponse(request, nullptr) &&
	    WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
				WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX) &&
	    status == 200) {
		char buffer[8192];
		DWORD read = 0;
		while (WinHttpReadData(request, buffer, sizeof(buffer), &read) && read)
			body.append(buffer, read);
	}
	for (HINTERNET handle : {request, connection, session})
		if (handle)
			WinHttpCloseHandle(handle);
	return body;
}

QCheckBox *toggle(QWidget *parent, const char *label, const char *key)
{
	auto *box = new QCheckBox(T(label), parent);
	box->setChecked(Kuro::get()->opt(key));
	QObject::connect(box, &QCheckBox::toggled, parent, [key](bool on) {
		Kuro::get()->cfg[key] = on;
		Kuro::get()->settingsEdited();
	});
	return box;
}

// The Kuro Scenes dock's own tabs, for this scene collection.
QWidget *tabsSection(QWidget *parent)
{
	auto *box = new QGroupBox(T("Settings.Tabs"), parent);
	auto *list = new QListWidget(box);
	auto refill = [list] {
		list->clear();
		for (const QJsonValue entry : Kuro::get()->col["tabs"].toArray())
			list->addItem(entry["name"].toString());
	};
	refill();

	auto *add = new QPushButton(T("Tab.New"), box);
	auto *rename = new QPushButton(T("Tab.Rename"), box);
	auto *remove = new QPushButton(T("Tab.Delete"), box);
	auto *row = new QHBoxLayout;
	row->addWidget(add);
	row->addWidget(rename);
	row->addWidget(remove);

	auto *hint = new QLabel(T("Settings.TabsHint"), box);
	hint->setObjectName("muted");
	hint->setWordWrap(true);

	auto *layout = new QVBoxLayout(box);
	layout->addWidget(hint);
	layout->addWidget(list);
	layout->addLayout(row);

	auto ask = [box](const QString &title, const QString &initial) {
		bool ok = false;
		const QString name =
			QInputDialog::getText(box, title, T("Tab.Name"), QLineEdit::Normal, initial, &ok).trimmed();
		return ok ? name : QString();
	};
	QObject::connect(add, &QPushButton::clicked, box, [ask, refill] {
		const QString name = ask(T("Tab.New"), {});
		if (!name.isEmpty()) {
			addSceneTab(name);
			refill();
		}
	});
	QObject::connect(rename, &QPushButton::clicked, box, [list, ask, refill] {
		const int row = list->currentRow();
		if (row < 0)
			return;
		const QString name = ask(T("Tab.Rename"), list->item(row)->text());
		if (!name.isEmpty()) {
			renameSceneTab(row, name);
			refill();
		}
	});
	QObject::connect(remove, &QPushButton::clicked, box, [list, refill] {
		const int row = list->currentRow();
		if (row < 0)
			return;
		removeSceneTab(row);
		refill();
	});
	return box;
}

QWidget *lookSection(QWidget *parent)
{
	auto *box = new QGroupBox(T("Settings.Look"), parent);
	auto *obs = new QRadioButton(T("Settings.ThemeObs"), box);
	auto *kuro = new QRadioButton(T("Settings.ThemeKuro"), box);
	(Kuro::get()->kuroTheme() ? kuro : obs)->setChecked(true);
	auto *themes = new QHBoxLayout;
	themes->addWidget(obs);
	themes->addWidget(kuro);
	themes->addStretch();
	QObject::connect(kuro, &QRadioButton::toggled, box, [](bool on) {
		Kuro::get()->cfg["theme"] = on ? "kuro" : "obs";
		Kuro::get()->settingsEdited();
	});

	auto *layout = new QVBoxLayout(box);
	layout->addLayout(themes);
	layout->addWidget(toggle(box, "Settings.ShowIcons", "showIcons"));
	layout->addWidget(toggle(box, "Settings.ShowColors", "showColors"));
	layout->addWidget(toggle(box, "Settings.SearchSources", "searchSources"));
	return box;
}

// A look-alike of a Kuro Bar button, so each section shows which button it
// is about. Not clickable. glyphName empty: a slot number instead.
QLabel *barButton(QWidget *parent, const QString &glyphName, const QString &number = {}, bool dim = false)
{
	auto *label = new QLabel(parent);
	label->setFixedSize(number.isEmpty() ? 40 : 32, 30);
	label->setAlignment(Qt::AlignCenter);
	const bool emergency = glyphName == "stop";
	const QColor face = parent->palette().color(QPalette::Button);
	QColor text = parent->palette().color(QPalette::ButtonText);
	if (dim)
		text.setAlpha(110);
	label->setStyleSheet(
		QStringLiteral(
			"QLabel { background: %1; border: %2; border-radius: 5px; color: %3; font-weight: bold; }")
			.arg(emergency ? QStringLiteral("transparent") : face.name(),
			     emergency ? QStringLiteral("2px solid #e0564f") : QStringLiteral("none"),
			     text.name(QColor::HexArgb)));
	if (number.isEmpty())
		label->setPixmap(glyph(glyphName, emergency ? QColor(0xe0, 0x56, 0x4f) : text, 18).pixmap(18, 18));
	else
		label->setText(number);
	return label;
}

// Version, update check against the public repo's latest release, and links.
QWidget *aboutSection(QWidget *parent)
{
	auto *box = new QGroupBox(T("Settings.About"), parent);
	auto *version = new QLabel(QStringLiteral("<b>Kuro Dock</b> %1").arg(QString::fromUtf8(PLUGIN_VERSION)), box);
	auto *check = new QPushButton(T("Update.Check"), box);
	auto *status = new QLabel(box);
	status->setObjectName("muted");
	status->setOpenExternalLinks(true);
	status->setWordWrap(true);
	auto *head = new QHBoxLayout;
	head->addWidget(version, 1);
	head->addWidget(check);

	auto *support =
		new QLabel(T("Settings.Support")
				   .arg(QStringLiteral("<a href=\"https://kurohiko.id\">kurohiko.id</a> · "
						       "<a href=\"https://ko-fi.com/kurohikoid\">Ko-fi</a> · "
						       "<a href=\"https://saweria.co/Kurohiko\">Saweria</a> · "
						       "<a href=\"https://kurohikotopup.com\">kurohikotopup.com</a>")),
			   box);
	support->setOpenExternalLinks(true);
	support->setWordWrap(true);

	auto *layout = new QVBoxLayout(box);
	layout->addLayout(head);
	layout->addWidget(status);
	layout->addWidget(support);

	QObject::connect(check, &QPushButton::clicked, box, [check, status] {
		check->setEnabled(false);
		status->setText(T("Update.Checking"));
		// The dialog may close before the answer comes: the reply goes back to
		// the UI thread and is dropped if the widgets are gone.
		// Known limit: detached thread; OBS quitting mid-check (up to ~40 s) could
		// outlive the DLL. Join on unload if that ever shows up in crash logs.
		std::thread([check = QPointer<QPushButton>(check), status = QPointer<QLabel>(status)] {
			const QByteArray body = httpsGet(L"api.github.com", L"/repos/Kurohiko-id/Kurodock/releases/latest");
			QMetaObject::invokeMethod(QCoreApplication::instance(), [check, status, body] {
				if (!check || !status)
					return;
				check->setEnabled(true);
				const QJsonObject release = QJsonDocument::fromJson(body).object();
				const QString tag = release["tag_name"].toString();
				if (tag.isEmpty()) {
					status->setText(T("Update.Failed"));
					return;
				}
				const QVersionNumber latest =
					QVersionNumber::fromString(tag.startsWith('v') ? tag.mid(1) : tag);
				const QVersionNumber mine = QVersionNumber::fromString(QString::fromUtf8(PLUGIN_VERSION));
				if (latest > mine)
					status->setText(T("Update.Available")
								.arg(latest.toString(),
								     release["html_url"].toString().toHtmlEscaped()));
				else
					status->setText(T("Update.Latest"));
			});
		}).detach();
	});
	return box;
}

QWidget *backSection(QWidget *parent)
{
	auto *box = new QGroupBox(T("Settings.Back"), parent);
	auto *back = new QComboBox(box);
	back->addItem(T("Settings.BackToggle"), "toggle");
	back->addItem(T("Settings.BackHistory"), "history");
	back->setCurrentIndex(Kuro::get()->cfg["backMode"].toString() == "history" ? 1 : 0);
	QObject::connect(back, &QComboBox::currentIndexChanged, box, [back] {
		Kuro::get()->cfg["backMode"] = back->currentData().toString();
		Kuro::get()->settingsEdited();
	});
	auto *row = new QHBoxLayout;
	row->addWidget(barButton(box, "back"));
	row->addWidget(back, 1);
	auto *hint = new QLabel(T("Settings.BackHint"), box);
	hint->setObjectName("muted");
	hint->setWordWrap(true);
	auto *layout = new QVBoxLayout(box);
	layout->addLayout(row);
	layout->addWidget(hint);
	return box;
}

QWidget *emergencySection(QWidget *parent)
{
	auto *box = new QGroupBox(T("Settings.Emergency"), parent);
	const QJsonObject current = Kuro::get()->cfg["emergency"].toObject();
	auto set = [](const char *key, const QJsonValue &value) {
		QJsonObject settings = Kuro::get()->cfg["emergency"].toObject();
		settings[key] = value;
		Kuro::get()->cfg["emergency"] = settings;
		Kuro::get()->settingsEdited();
	};
	// A combo box whose items carry the stored value.
	auto choice = [box, set](const char *key, const QString &now,
				 const QList<QPair<const char *, QString>> &items) {
		auto *combo = new QComboBox(box);
		for (const auto &item : items)
			combo->addItem(T(item.first), item.second);
		combo->setCurrentIndex(std::max(0, combo->findData(now)));
		QObject::connect(combo, &QComboBox::currentIndexChanged, box,
				 [combo, key, set] { set(key, combo->currentData().toString()); });
		return combo;
	};
	// A read-only path with a Browse button; picking a file also selects
	// "own file" in the combo next to it.
	auto fileRow = [box, set](const char *key, const QString &filter, QComboBox *combo) {
		auto *path = new QLineEdit(Kuro::get()->cfg["emergency"].toObject()[key].toString(), box);
		path->setReadOnly(true);
		auto *browse = new QPushButton(T("Settings.Browse"), box);
		QObject::connect(browse, &QPushButton::clicked, box, [box, path, key, filter, combo, set] {
			const QString file = QFileDialog::getOpenFileName(box, T("Settings.Browse"), {}, filter);
			if (file.isEmpty())
				return;
			path->setText(file);
			set(key, file);
			combo->setCurrentIndex(combo->findData("file"));
		});
		auto *row = new QHBoxLayout;
		row->addWidget(path);
		row->addWidget(browse);
		return row;
	};

	auto *hint = new QLabel(T("Settings.EmergencyHint"), box);
	hint->setObjectName("muted");
	hint->setWordWrap(true);
	auto *enabled = new QCheckBox(T("Settings.EmergencyEnabled"), box);
	enabled->setChecked(current["enabled"].toBool(true));
	QObject::connect(enabled, &QCheckBox::toggled, box, [set](bool on) { set("enabled", on); });

	QComboBox *look = choice("mode", Kuro::get()->emergencyMode(),
				 {{"Settings.LookSenja", "senja"},
				  {"Settings.LookTape", "tape"},
				  {"Settings.EmergencyDark", "dark"},
				  {"Settings.EmergencyFile", "file"}});
	QHBoxLayout *lookFile =
		fileRow("file", "Image/Video (*.webm *.mp4 *.mov *.mkv *.png *.jpg *.jpeg *.gif)", look);

	QComboBox *lang =
		choice("lang", current["lang"].toString("id"), {{"Settings.LangId", "id"}, {"Settings.LangEn", "en"}});

	QComboBox *music = choice(
		"music", current["music"].toString("lofi"),
		{{"Settings.MusicLofi", "lofi"}, {"Settings.MusicNone", "none"}, {"Settings.MusicFile", "file"}});
	QHBoxLayout *musicFile = fileRow("musicFile", "Audio (*.mp3 *.ogg *.opus *.wav *.flac *.m4a)", music);

	auto *volume = new QSlider(Qt::Horizontal, box);
	volume->setRange(0, 100);
	volume->setValue(current["volume"].toInt(60));
	auto *volumeText = new QLabel(QString::number(volume->value()) + "%", box);
	volumeText->setMinimumWidth(36);
	QObject::connect(volume, &QSlider::valueChanged, box,
			 [volumeText](int value) { volumeText->setText(QString::number(value) + "%"); });
	// Saved on release: every step of a drag would rebuild nothing but still write the config.
	QObject::connect(volume, &QSlider::sliderReleased, box, [volume, set] { set("volume", volume->value()); });
	QObject::connect(volume, &QSlider::actionTriggered, box, [volume, set](int action) {
		if (action != QAbstractSlider::SliderMove)
			QMetaObject::invokeMethod(
				volume, [volume, set] { set("volume", volume->value()); }, Qt::QueuedConnection);
	});
	auto *volumeRow = new QHBoxLayout;
	volumeRow->addWidget(volume, 1);
	volumeRow->addWidget(volumeText);

	auto *mute = new QCheckBox(T("Settings.EmergencyMute"), box);
	mute->setChecked(current["mute"].toBool());
	QObject::connect(mute, &QCheckBox::toggled, box, [set](bool on) { set("mute", on); });

	auto *hotkey = new QLabel(T("Settings.EmergencyHotkey"), box);
	hotkey->setObjectName("muted");
	hotkey->setWordWrap(true);

	auto *form = new QFormLayout;
	form->addRow(T("Settings.EmergencyLook"), look);
	form->addRow(QString(), lookFile);
	form->addRow(T("Settings.EmergencyLang"), lang);
	form->addRow(T("Settings.EmergencyMusic"), music);
	form->addRow(QString(), musicFile);
	form->addRow(T("Settings.EmergencyVolume"), volumeRow);

	auto *head = new QHBoxLayout;
	head->addWidget(barButton(box, "stop"));
	head->addWidget(hint, 1);
	auto *layout = new QVBoxLayout(box);
	layout->addLayout(head);
	layout->addWidget(enabled);
	layout->addLayout(form);
	layout->addWidget(mute);
	layout->addWidget(hotkey);
	return box;
}

QWidget *layoutSection(QWidget *parent)
{
	auto *box = new QGroupBox(T("Settings.Layouts"), parent);
	auto *hint = new QLabel(T("Settings.LayoutsHint"), box);
	hint->setObjectName("muted");
	hint->setWordWrap(true);
	auto *layout = new QVBoxLayout(box);
	layout->addWidget(hint);

	for (int slot = 1; slot <= Kuro::LayoutSlots; slot++) {
		auto *row = new QHBoxLayout;
		auto *status = new QLabel(box);
		auto *save = new QPushButton(T("Settings.LayoutSave"), box);
		auto *clear = new QPushButton(T("Settings.LayoutClear"), box);
		// The slot's Kuro Bar button, dim while empty, as on the bar.
		auto refresh = [box, row, status, clear, slot] {
			const bool saved = Kuro::get()->hasLayout(slot);
			status->setText(T(saved ? "Settings.LayoutSaved" : "Settings.LayoutEmpty"));
			clear->setEnabled(saved);
			if (QLayoutItem *old = row->takeAt(0)) {
				delete old->widget();
				delete old;
			}
			row->insertWidget(0, barButton(box, QString(), QString::number(slot), !saved));
		};
		row->addWidget(new QWidget(box)); // placeholder for the button refresh() puts first
		refresh();
		QObject::connect(Kuro::get(), &Kuro::layoutsChanged, box, refresh);
		QObject::connect(save, &QPushButton::clicked, box, [slot] { Kuro::get()->saveLayout(slot); });
		QObject::connect(clear, &QPushButton::clicked, box, [slot] { Kuro::get()->clearLayout(slot); });
		row->addWidget(status, 1);
		row->addWidget(save);
		row->addWidget(clear);
		layout->addLayout(row);
	}
	return box;
}

} // namespace

void showSettingsDialog(QWidget *parent)
{
	static QPointer<QDialog> open;
	if (open) {
		open->raise();
		open->activateWindow();
		return;
	}

	auto *dialog = new QDialog(parent);
	open = dialog;
	dialog->setAttribute(Qt::WA_DeleteOnClose);
	dialog->setWindowTitle(T("Settings.Title"));
	// The theme goes on an inner widget: renaming a top-level window upsets Qt.
	auto *content = new QWidget(dialog);
	Kuro::get()->style(content);
	QObject::connect(Kuro::get(), &Kuro::settingsChanged, content, [content] { Kuro::get()->style(content); });

	auto *left = new QVBoxLayout;
	left->addWidget(tabsSection(content));
	left->addWidget(lookSection(content));
	left->addWidget(layoutSection(content));
	auto *right = new QVBoxLayout;
	right->addWidget(emergencySection(content));
	right->addWidget(backSection(content));
	right->addWidget(aboutSection(content));
	right->addStretch();
	auto *columns = new QHBoxLayout;
	columns->addLayout(left, 1);
	columns->addLayout(right, 1);

	auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, content);
	QObject::connect(buttons, &QDialogButtonBox::rejected, dialog, &QDialog::close);

	auto *inner = new QVBoxLayout(content);
	inner->addLayout(columns);
	inner->addWidget(buttons);
	auto *layout = new QVBoxLayout(dialog);
	layout->setContentsMargins(0, 0, 0, 0);
	layout->addWidget(content);
	dialog->resize(760, 560);
	dialog->show();
}
