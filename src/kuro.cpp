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

#include <obs-module.h>
#include <graphics/vec2.h>
#include <util/config-file.h>

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QDockWidget>
#include <QEvent>
#include <QFile>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHash>
#include <QJsonDocument>
#include <QMainWindow>
#include <QPainter>
#include <QPainterPath>
#include <QSaveFile>

#include <algorithm>
#include <cmath>

namespace {

Kuro *instance = nullptr;

constexpr const char *SaveKey = "kuro-scenes";          // old format: an object
constexpr const char *SaveJsonKey = "kuro-scenes-json"; // current format: a JSON string
constexpr const char *EmergencySceneName = "Kuro Emergency";
constexpr const char *EmergencySourceName = "Kuro Emergency BG";
constexpr const char *EmergencyMusicName = "Kuro Emergency Music";

// Applied to our dock widgets only, never to the rest of OBS.
constexpr const char *KuroQss = R"(
#kuroRoot { background: #1b1d24; color: #e6e8ec; }
#kuroRoot QTabBar { background: transparent; }
#kuroRoot QTabBar::tab { background: transparent; color: #8a90a0; border: none; border-radius: 6px; padding: 6px 12px; margin: 0 4px 2px 0; min-width: 0; }
#kuroRoot QTabBar::tab:selected { background: #2c303b; color: #e6e8ec; }
#kuroRoot QTabBar::tab:hover:!selected { background: #23262f; color: #e6e8ec; }
#kuroRoot QTabWidget::pane { border: none; }
#kuroRoot QLabel, #kuroRoot QCheckBox { color: #e6e8ec; }
#kuroRoot QLabel#muted { color: #a3a9b8; }
#kuroRoot QLineEdit { background: #13151a; color: #e6e8ec; border: 1px solid #2f3340; border-radius: 6px; padding: 0 6px; min-height: 30px; }
#kuroRoot QLineEdit:focus { border-color: #7da2ff; }
#kuroRoot QToolButton#dockSettings { background: transparent; padding: 0; border-radius: 4px; }
#kuroRoot QToolButton#dockSettings:hover { background: #3a3e4a; }
#kuroRoot QToolButton#tabAdd { background: transparent; padding: 0; border-radius: 6px; }
#kuroRoot QToolButton#tabAdd:hover { background: #23262f; }
#kuroRoot QTreeWidget, #kuroRoot QListWidget { background: #1b1d24; color: #e6e8ec; border: none; outline: 0; }
#kuroRoot QTreeView::item { border: none; }
#kuroRoot QScrollBar:vertical { background: transparent; width: 8px; margin: 0; }
#kuroRoot QScrollBar::handle:vertical { background: #474c5a; border-radius: 4px; min-height: 24px; }
#kuroRoot QScrollBar::add-line, #kuroRoot QScrollBar::sub-line, #kuroRoot QScrollBar::add-page, #kuroRoot QScrollBar::sub-page { background: none; height: 0; }
#kuroRoot QGroupBox { color: #e6e8ec; font-weight: bold; border: 1px solid #3a3e4a; border-radius: 6px; margin-top: 10px; padding: 12px 8px 8px; }
#kuroRoot QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 4px; }
#kuroRoot QRadioButton { color: #e6e8ec; }
#kuroRoot QListWidget::item { padding: 6px; border-radius: 4px; }
#kuroRoot QListWidget::item:selected { background: #2f3b5c; color: #e6e8ec; }
#kuroRoot QPlainTextEdit { background: #15171c; color: #e6e8ec; border: 1px solid #3a3e4a; border-radius: 4px; padding: 6px; }
#kuroRoot QPushButton, #kuroRoot QToolButton { background: #2c303b; color: #e6e8ec; border: none; border-radius: 6px; padding: 7px 14px; }
#kuroRoot QPushButton:hover, #kuroRoot QToolButton:hover { background: #373b48; }
#kuroRoot QPushButton:pressed, #kuroRoot QToolButton:pressed { background: #23262f; }
#kuroRoot QToolButton#barBtn { padding: 0; font-weight: 600; }
#kuroRoot QToolButton#barBtn[empty="true"] { color: #5d6372; }
#kuroRoot QComboBox { background: #15171c; color: #e6e8ec; border: 1px solid #3a3e4a; border-radius: 4px; padding: 4px 8px; }
#kuroRoot QComboBox QAbstractItemView { background: #1b1d23; color: #e6e8ec; selection-background-color: #2f3b5c; }
#kuroRoot QPushButton#emergency { background: transparent; border: 2px solid #e0564f; color: #ffb4ae; font-weight: bold; }
#kuroRoot QPushButton#emergency:checked { background: #c62f2f; color: #ffffff; }
#kuroRoot QMenu { background: #1b1d23; color: #e6e8ec; border: 1px solid #4a4f5e; border-radius: 6px; padding: 5px; }
#kuroRoot QMenu::item { padding: 6px 18px; border-radius: 4px; }
#kuroRoot QMenu::item:selected { background: #2f3b5c; }
#kuroRoot QMenu::item:disabled { color: #a3a9b8; }
#kuroRoot QMenu::separator { height: 1px; background: #3a3e4a; margin: 5px 2px; }
)";

QString moduleFile(const char *relative)
{
	char *path = obs_module_file(relative);
	const QString result = QString::fromUtf8(path ? path : "");
	bfree(path);
	return result;
}

} // namespace

QString T(const char *key)
{
	return QString::fromUtf8(obs_module_text(key));
}

QString uuidOf(obs_source_t *source)
{
	return source ? QString::fromUtf8(obs_source_get_uuid(source)) : QString();
}

// Drawn on a 16-unit grid at 2x for high-DPI screens.
static QIcon drawGlyph(const QString &name, const QColor &color, int size)
{
	QPixmap pm(size * 2, size * 2);
	pm.setDevicePixelRatio(2);
	pm.fill(Qt::transparent);
	QPainter p(&pm);
	p.setRenderHint(QPainter::Antialiasing);
	p.scale(size / 16.0, size / 16.0);
	p.setPen(QPen(color, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
	p.setBrush(Qt::NoBrush);

	if (name == "search") {
		p.drawEllipse(QPointF(7, 7), 4.5, 4.5);
		p.drawLine(QPointF(10.5, 10.5), QPointF(14, 14));
	} else if (name == "stop") { // octagon with an exclamation mark
		p.drawPolygon(
			QPolygonF({QPointF(5.5, 1.7), QPointF(10.5, 1.7), QPointF(14.3, 5.5), QPointF(14.3, 10.5),
				   QPointF(10.5, 14.3), QPointF(5.5, 14.3), QPointF(1.7, 10.5), QPointF(1.7, 5.5)}));
		p.drawLine(QPointF(8, 5), QPointF(8, 8.7));
		p.drawPoint(QPointF(8, 11.1));
	} else if (name == "sync") { // two arrows chasing each other round a circle
		QPainterPath arcs;
		arcs.arcMoveTo(QRectF(2.7, 2.7, 10.6, 10.6), 10);
		arcs.arcTo(QRectF(2.7, 2.7, 10.6, 10.6), 10, 140);
		arcs.arcMoveTo(QRectF(2.7, 2.7, 10.6, 10.6), 190);
		arcs.arcTo(QRectF(2.7, 2.7, 10.6, 10.6), 190, 140);
		p.drawPath(arcs);
		p.drawPolyline(QPolygonF({QPointF(2.4, 2.9), QPointF(2.9, 5.9), QPointF(5.9, 5.4)}));
		p.drawPolyline(QPolygonF({QPointF(13.6, 13.1), QPointF(13.1, 10.1), QPointF(10.1, 10.6)}));
	} else if (name == "star" || name == "star-filled") {
		QPolygonF star;
		for (int i = 0; i < 10; i++) {
			const double r = i % 2 ? 3.1 : 6.8, a = (i * 36 - 90) * M_PI / 180;
			star << QPointF(8 + r * std::cos(a), 8.6 + r * std::sin(a));
		}
		if (name == "star-filled")
			p.setBrush(color);
		p.drawPolygon(star);
	} else if (name == "monitor") {
		p.drawRoundedRect(QRectF(1.5, 2.5, 13, 9), 1, 1);
		p.drawLine(QPointF(5.5, 14), QPointF(10.5, 14));
		p.drawLine(QPointF(8, 11.5), QPointF(8, 14));
	} else if (name == "plus") {
		p.drawLine(QPointF(8, 3), QPointF(8, 13));
		p.drawLine(QPointF(3, 8), QPointF(13, 8));
	} else if (name == "back") { // a "return" arrow
		p.drawPolyline(QPolygonF({QPointF(6.5, 3), QPointF(3, 6.5), QPointF(6.5, 10)}));
		QPainterPath path;
		path.moveTo(3, 6.5);
		path.lineTo(10, 6.5);
		path.cubicTo(14.5, 6.5, 14.5, 13, 10, 13);
		path.lineTo(6, 13);
		p.drawPath(path);
	} else if (name == "eye" || name == "eye-off") {
		QPainterPath eye;
		eye.moveTo(1.5, 8);
		eye.quadTo(8, 1.5, 14.5, 8);
		eye.quadTo(8, 14.5, 1.5, 8);
		p.drawPath(eye);
		p.drawEllipse(QPointF(8, 8), 2.2, 2.2);
		if (name == "eye-off")
			p.drawLine(QPointF(3, 13), QPointF(13, 3));
	} else if (name == "chevron") {
		p.drawPolyline(QPolygonF({QPointF(6, 4), QPointF(10, 8), QPointF(6, 12)}));
	}
	p.end();
	return QIcon(pm);
}

// Rows paint glyphs on every repaint (each mouse move during a drag), so each
// one is drawn once and reused. UI thread only.
QIcon glyph(const QString &name, const QColor &color, int size)
{
	static QHash<QString, QIcon> cache;
	const QString key = name + color.name(QColor::HexArgb) + QString::number(size);
	auto it = cache.find(key);
	if (it == cache.end())
		it = cache.insert(key, drawGlyph(name, color, size));
	return *it;
}

void Kuro::create(QWidget *mainWindow)
{
	if (!instance)
		instance = new Kuro(mainWindow);
}

Kuro *Kuro::get()
{
	return instance;
}

QString Kuro::configDir()
{
	char *path = obs_module_config_path("");
	const QString dir = QString::fromUtf8(path ? path : "");
	bfree(path);
	QDir().mkpath(dir);
	return dir.endsWith('/') ? dir : dir + '/';
}

Kuro::Kuro(QWidget *mainWindow) : QObject(mainWindow), window(mainWindow)
{
	instance = this; // the docks created below already call Kuro::get()

	// Inter (OFL) for the Kuro theme; only the Kuro stylesheet asks for it.
	for (const char *font : {"fonts/Inter-Regular.ttf", "fonts/Inter-SemiBold.ttf"})
		QFontDatabase::addApplicationFont(moduleFile(font));

	QFile file(configDir() + "config.json");
	if (file.open(QIODevice::ReadOnly))
		cfg = QJsonDocument::fromJson(file.readAll()).object();

	saveTimer.setSingleShot(true);
	saveTimer.setInterval(800);
	connect(&saveTimer, &QTimer::timeout, this, &Kuro::saveCfg);
	// Saving writes the whole scene collection (megabytes for a big one), so
	// a burst of edits (drags, toggles) is written once, a moment later. OBS
	// also saves on exit, which picks up anything still pending.
	colSaveTimer.setSingleShot(true);
	colSaveTimer.setInterval(1500);
	connect(&colSaveTimer, &QTimer::timeout, this, [] { obs_frontend_save(); });

	obs_frontend_add_event_callback(onEvent, this);
	obs_frontend_add_save_callback(onSave, this);
	renameSignal.Connect(obs_get_signal_handler(), "source_rename", onRename, this);
	obs_frontend_add_tools_menu_item(
		obs_module_text("Settings.Menu"), [](void *) { showSettingsDialog(Kuro::get()->mainWindow()); },
		nullptr);

	// Hotkey callbacks arrive on OBS's hotkey thread.
	hotkey = obs_hotkey_register_frontend(
		"KuroScenes.Emergency", obs_module_text("Hotkey.Emergency"),
		[](void *self, obs_hotkey_id, obs_hotkey_t *, bool pressed) {
			auto *kuro = static_cast<Kuro *>(self);
			if (pressed)
				QMetaObject::invokeMethod(
					kuro, [kuro] { kuro->toggleEmergency(); }, Qt::QueuedConnection);
		},
		this);
	const QByteArray saved = cfg["hotkey"].toString().toUtf8();
	if (!saved.isEmpty()) {
		OBSDataAutoRelease data = obs_data_create_from_json(saved.constData());
		OBSDataArrayAutoRelease bindings = obs_data_get_array(data, "bindings");
		obs_hotkey_load(hotkey, bindings);
	}

	addDockWidget(AllDockId, T("Dock.All"), makeSceneDock(AllDockId, true, window), false);
	addDockWidget(BarDockId, T("Dock.Bar"), makeBarDock(window), false);
	addDockWidget(NotesDockId, T("Dock.Notes"), makeNotesDock(window), false);
}

Kuro::~Kuro()
{
	obs_frontend_remove_save_callback(onSave, this);
	obs_frontend_remove_event_callback(onEvent, this);
	instance = nullptr;
}

void Kuro::addDockWidget(const QString &id, const QString &title, QWidget *widget, bool show)
{
	obs_frontend_add_dock_by_id(id.toUtf8().constData(), title.toUtf8().constData(), widget);
	// OBS restores placement for docks that exist at startup. One created
	// later has no saved placement, so pop it up where the user can see it.
	auto *dockWidget = qobject_cast<QDockWidget *>(widget->parentWidget());
	if (show && dockWidget) {
		dockWidget->setFloating(true);
		dockWidget->show();
	}
}

void Kuro::showDock(const char *id)
{
	if (auto *dockWidget = window->findChild<QDockWidget *>(QString::fromUtf8(id))) {
		dockWidget->show();
		dockWidget->raise();
	}
}

void Kuro::saveCfg()
{
	saveTimer.stop();
	QSaveFile file(configDir() + "config.json"); // atomic: a crash mid-write keeps the old file
	if (file.open(QIODevice::WriteOnly)) {
		file.write(QJsonDocument(cfg).toJson());
		file.commit();
	}
}

void Kuro::saveCfgSoon()
{
	saveTimer.start();
}

void Kuro::saveCol()
{
	syncTabDocks();
	emit scenesChanged();
	colSaveTimer.start();
}

void Kuro::settingsEdited()
{
	saveCfg();
	emit settingsChanged();
	emit scenesChanged();
	emit emergencyChanged();
}

QJsonObject Kuro::dock(const QString &id) const
{
	return col["docks"].toObject()[id].toObject();
}

void Kuro::setDock(const QString &id, const QJsonObject &data)
{
	QJsonObject docks = col["docks"].toObject();
	docks[id] = data;
	col["docks"] = docks;
}

// "senja" or "tape" (built-in loops), "dark" or "file".
QString Kuro::emergencyMode() const
{
	return cfg["emergency"].toObject()["mode"].toString("senja");
}

void Kuro::activateScene(obs_source_t *scene, bool doubleClick)
{
	if (!scene)
		return;

	if (!obs_frontend_preview_program_mode_active()) {
		if (!doubleClick)
			obs_frontend_set_current_scene(scene);
		return;
	}

	// Studio mode: a click only ever changes Preview. Program changes on a
	// double click, and only if the user enabled that in OBS's own settings,
	// same as the built-in scene list.
	if (!doubleClick)
		obs_frontend_set_current_preview_scene(scene);
	else if (config_get_bool(obs_frontend_get_user_config(), "BasicWindow", "TransitionOnDoubleClick"))
		obs_frontend_set_current_scene(scene);
}

// Finds or creates the emergency scene and fills it according to settings.
// The content is rebuilt on every activation so a settings change always
// takes effect.
OBSSourceAutoRelease Kuro::emergencyScene()
{
	OBSSourceAutoRelease source = obs_get_source_by_name(EmergencySceneName);
	if (!source) {
		OBSSceneAutoRelease created = obs_scene_create(EmergencySceneName);
		source = obs_source_get_ref(obs_scene_get_source(created));
	}
	obs_scene_t *scene = obs_scene_from_source(source);
	if (!scene)
		return nullptr; // the name is taken by something that is not a scene

	// Collect first: removing items while the scene enumerates them is unsafe.
	QList<obs_sceneitem_t *> old;
	obs_scene_enum_items(
		scene,
		[](obs_scene_t *, obs_sceneitem_t *item, void *list) {
			obs_sceneitem_addref(item);
			static_cast<QList<obs_sceneitem_t *> *>(list)->append(item);
			return true;
		},
		&old);
	for (obs_sceneitem_t *item : old) {
		obs_sceneitem_remove(item);
		obs_sceneitem_release(item);
	}

	obs_video_info video = {};
	obs_get_video_info(&video);
	const int width = video.base_width ? (int)video.base_width : 1920;
	const int height = video.base_height ? (int)video.base_height : 1080;

	const QJsonObject settings = cfg["emergency"].toObject();
	const QString lang = settings["lang"].toString("id") == "en" ? "en" : "id";
	const QString mode = emergencyMode();
	const QString file =
		mode == "file" ? settings["file"].toString()
		: mode == "dark"
			? QString()
			: moduleFile(QStringLiteral("emergency/%1-%2.webm").arg(mode, lang).toUtf8().constData());

	OBSDataAutoRelease data = obs_data_create();
	const char *type = "color_source";
	if (file.isEmpty() || !QFileInfo::exists(file)) {
		obs_data_set_int(data, "color", 0xFF000000);
		obs_data_set_int(data, "width", width);
		obs_data_set_int(data, "height", height);
	} else if (QStringList{"webm", "mp4", "mov", "mkv"}.contains(QFileInfo(file).suffix().toLower())) {
		type = "ffmpeg_source";
		obs_data_set_bool(data, "is_local_file", true);
		obs_data_set_string(data, "local_file", file.toUtf8().constData());
		obs_data_set_bool(data, "looping", true);
		obs_data_set_bool(data, "restart_on_activate", true);
		obs_data_set_bool(data, "close_when_inactive", true);
	} else {
		type = "image_source";
		obs_data_set_string(data, "file", file.toUtf8().constData());
	}

	OBSSourceAutoRelease content =
		obs_source_create(obs_get_latest_input_type_id(type), EmergencySourceName, data, nullptr);
	if (obs_sceneitem_t *item = obs_scene_add(scene, content)) {
		vec2 bounds;
		vec2_set(&bounds, (float)width, (float)height);
		obs_sceneitem_set_bounds_type(item, OBS_BOUNDS_SCALE_OUTER);
		obs_sceneitem_set_bounds(item, &bounds);
	}

	// Music on top, looping, from the start each time.
	const QString musicMode = settings["music"].toString("lofi");
	const QString music = musicMode == "file"   ? settings["musicFile"].toString()
			      : musicMode == "lofi" ? moduleFile("emergency/lofi.ogg")
						    : QString();
	if (!music.isEmpty() && QFileInfo::exists(music)) {
		OBSDataAutoRelease audio = obs_data_create();
		obs_data_set_bool(audio, "is_local_file", true);
		obs_data_set_string(audio, "local_file", music.toUtf8().constData());
		obs_data_set_bool(audio, "looping", true);
		obs_data_set_bool(audio, "restart_on_activate", true);
		obs_data_set_bool(audio, "close_when_inactive", true);
		OBSSourceAutoRelease player = obs_source_create(obs_get_latest_input_type_id("ffmpeg_source"),
								EmergencyMusicName, audio, nullptr);
		const double volume = std::clamp(settings["volume"].toInt(60), 0, 100) / 100.0;
		obs_source_set_volume(player, (float)(volume * volume)); // squared: the slider feels even
		obs_scene_add(scene, player);
	}
	return source;
}

void Kuro::toggleEmergency()
{
	const QJsonObject settings = cfg["emergency"].toObject();
	if (!emergencyActive && !settings["enabled"].toBool(true))
		return;

	if (!emergencyActive) {
		OBSSourceAutoRelease scene = emergencyScene();
		if (!scene)
			return;
		OBSSourceAutoRelease current = obs_frontend_get_current_scene();
		if (current != scene)
			sceneBeforeEmergency = uuidOf(current);
		// In studio mode this goes straight to Program, which is the point.
		obs_frontend_set_current_scene(scene);

		mutedByEmergency.clear();
		if (settings["mute"].toBool()) {
			obs_enum_sources(
				[](void *list, obs_source_t *source) {
					if ((obs_source_get_output_flags(source) & OBS_SOURCE_AUDIO) &&
					    !obs_source_muted(source) &&
					    strcmp(obs_source_get_name(source), EmergencyMusicName) != 0) {
						obs_source_set_muted(source, true);
						static_cast<QStringList *>(list)->append(uuidOf(source));
					}
					return true;
				},
				&mutedByEmergency);
		}
		emergencyActive = true;
	} else {
		endEmergency(sceneBeforeEmergency, mutedByEmergency);
	}
	// The state goes into the collection (see onSave), so save it soon: if
	// OBS dies now, the next start still knows what to unmute.
	colSaveTimer.start();
	emit emergencyChanged();
}

// The scene Back goes to: during Emergency the one before it (which also
// ends it), otherwise the newest history entry that still exists (scenes
// can be deleted meanwhile).
QString Kuro::backTarget() const
{
	if (emergencyActive)
		return sceneBeforeEmergency;
	for (int i = int(sceneHistory.size()) - 1; i >= 0; i--) {
		OBSSourceAutoRelease scene = obs_get_source_by_uuid(sceneHistory[i].toUtf8().constData());
		if (scene)
			return sceneHistory[i];
	}
	return QString();
}

// A B C D, then Back: C D C D ... ("toggle", the default) or C B A
// ("history"). The history is updated right here rather than from the
// scene-change event, which can still report the old scene mid-transition.
void Kuro::goBack()
{
	const QString target = backTarget();
	OBSSourceAutoRelease scene = obs_get_source_by_uuid(target.toUtf8().constData());
	if (!scene)
		return;
	if (!emergencyActive) {
		// Take the target off, with any deleted scenes above it.
		while (!sceneHistory.isEmpty() && sceneHistory.takeLast() != target) {
		}
		if (cfg["backMode"].toString() != "history")
			sceneHistory.append(lastScene); // so the next Back returns here
		leftScene = lastScene;
		lastScene = target;
		backPressed.start();
	}
	obs_frontend_set_current_scene(scene);
	emit marksChanged();
}

QString Kuro::previousSceneName() const
{
	OBSSourceAutoRelease scene = obs_get_source_by_uuid(backTarget().toUtf8().constData());
	return scene ? QString::fromUtf8(obs_source_get_name(scene)) : QString();
}

// Back to the scene from before, and unmute only what Emergency muted; the
// user's own mutes stay.
// returnTo empty: stay on the current scene (the user already left).
// By value: the caller may pass the members this clears.
void Kuro::endEmergency(QString returnTo, QStringList muted)
{
	// First, so the scene change below does not end it a second time.
	emergencyActive = false;
	mutedByEmergency.clear();
	OBSSourceAutoRelease previous = obs_get_source_by_uuid(returnTo.toUtf8().constData());
	if (previous)
		obs_frontend_set_current_scene(previous);
	for (const QString &uuid : muted) {
		OBSSourceAutoRelease source = obs_get_source_by_uuid(uuid.toUtf8().constData());
		if (source)
			obs_source_set_muted(source, false);
	}
}

// Presses each browser source's own "Refresh cache of current page" button.
void Kuro::refreshBrowsers()
{
	obs_enum_sources(
		[](void *, obs_source_t *source) {
			if (strcmp(obs_source_get_unversioned_id(source), "browser_source") != 0)
				return true;
			if (obs_properties_t *props = obs_source_properties(source)) {
				if (obs_property_t *button = obs_properties_get(props, "refreshnocache"))
					obs_property_button_clicked(button, source);
				obs_properties_destroy(props);
			}
			return true;
		},
		nullptr);
}

// A layout slot keeps the main window's size and position, where every dock
// sits, and which docks were open. Restoring closes any dock opened since.
bool Kuro::hasLayout(int slot) const
{
	return cfg["layouts"].toObject().contains(QString::number(slot));
}

void Kuro::saveLayout(int slot)
{
	auto *main = qobject_cast<QMainWindow *>(window);
	if (!main)
		return;
	QStringList open;
	for (QDockWidget *dock : main->findChildren<QDockWidget *>()) {
		if (dock->isVisible())
			open.append(dock->objectName());
	}
	QJsonObject layouts = cfg["layouts"].toObject();
	layouts[QString::number(slot)] = QJsonObject{{"geometry", QString::fromLatin1(main->saveGeometry().toBase64())},
						     {"state", QString::fromLatin1(main->saveState().toBase64())},
						     {"open", QJsonArray::fromStringList(open)}};
	cfg["layouts"] = layouts;
	saveCfg();
	emit layoutsChanged();
}

void Kuro::restoreLayout(int slot)
{
	auto *main = qobject_cast<QMainWindow *>(window);
	const QJsonObject layout = cfg["layouts"].toObject()[QString::number(slot)].toObject();
	if (!main || layout.isEmpty())
		return;
	main->restoreGeometry(QByteArray::fromBase64(layout["geometry"].toString().toLatin1()));
	main->restoreState(QByteArray::fromBase64(layout["state"].toString().toLatin1()));
	// restoreState leaves docks it does not know about as they are.
	QStringList open;
	for (const QJsonValue &name : layout["open"].toArray())
		open.append(name.toString());
	for (QDockWidget *dock : main->findChildren<QDockWidget *>()) {
		if (!open.contains(dock->objectName()))
			dock->hide();
	}
}

void Kuro::clearLayout(int slot)
{
	QJsonObject layouts = cfg["layouts"].toObject();
	layouts.remove(QString::number(slot));
	cfg["layouts"] = layouts;
	saveCfg();
	emit layoutsChanged();
}

void Kuro::style(QWidget *root) const
{
	// Docks call this on every update; re-applying the same sheet would
	// re-polish the whole dock each time.
	const QString sheet = kuroTheme() ? QString::fromUtf8(KuroQss) : QString();
	if (root->objectName() == "kuroRoot" && root->styleSheet() == sheet)
		return;
	root->setObjectName("kuroRoot");
	root->setAttribute(Qt::WA_StyledBackground); // a plain QWidget paints no stylesheet background without it
	root->setStyleSheet(sheet);
	// Inter for the Kuro theme: set on the root, inherited by every child
	// (cheaper than a stylesheet font rule matched against each widget).
	QFont font = QApplication::font();
	if (kuroTheme())
		font.setFamilies({"Inter", "Segoe UI"});
	root->setFont(font);
}

// OBS exposes its themed source icons as properties of the main window.
QIcon Kuro::icon(const char *mainWindowProperty) const
{
	return window->property(mainWindowProperty).value<QIcon>();
}

void Kuro::storeHotkey()
{
	OBSDataArrayAutoRelease bindings = obs_hotkey_save(hotkey);
	OBSDataAutoRelease data = obs_data_create();
	obs_data_set_array(data, "bindings", bindings);
	cfg["hotkey"] = QString::fromUtf8(obs_data_get_json(data));
}

void Kuro::onEvent(enum obs_frontend_event event, void *self)
{
	auto *kuro = static_cast<Kuro *>(self);

	switch (event) {
	case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
		// The scene to return to belonged to the previous collection.
		kuro->emergencyActive = false;
		kuro->mutedByEmergency.clear();
		// Back history belonged to the previous collection too.
		{
			OBSSourceAutoRelease current = obs_frontend_get_current_scene();
			kuro->lastScene = current ? uuidOf(current) : QString();
			kuro->sceneHistory.clear();
		}
		emit kuro->emergencyChanged();
		[[fallthrough]];
	case OBS_FRONTEND_EVENT_FINISHED_LOADING:
	case OBS_FRONTEND_EVENT_SCENE_LIST_CHANGED:
		if (event == OBS_FRONTEND_EVENT_FINISHED_LOADING) {
			kuro->loaded = true;
			// A tab dock created before OBS restored its window layout may
			// have no saved place yet; make sure a detached tab is visible.
			for (const QString &tabId : kuro->tabDocks) {
				auto *dw = kuro->window->findChild<QDockWidget *>(TabDockPrefix + tabId);
				if (dw && !dw->isVisible()) {
					dw->setFloating(true);
					dw->show();
				}
			}
		}
		emit kuro->scenesChanged();
		break;
	case OBS_FRONTEND_EVENT_SCENE_CHANGED: {
		OBSSourceAutoRelease current = obs_frontend_get_current_scene();
		const bool onEmergency = current && strcmp(obs_source_get_name(current), EmergencySceneName) == 0;
		// Program moved off the emergency scene (the user picked another
		// scene, or Back): Emergency is over. Give the audio back, stay there.
		if (kuro->emergencyActive && !onEmergency) {
			kuro->endEmergency(QString(), kuro->mutedByEmergency);
			kuro->colSaveTimer.start();
			emit kuro->emergencyChanged();
		}
		// History for Back, without the emergency scene.
		const QString uuid = current ? uuidOf(current) : QString();
		// Right after Back, a report of the scene it just left is stale.
		const bool stale = kuro->backPressed.isValid() && kuro->backPressed.elapsed() < 1000 &&
				   uuid == kuro->leftScene;
		if (current && !onEmergency && !stale && uuid != kuro->lastScene) {
			if (!kuro->lastScene.isEmpty()) {
				kuro->sceneHistory.append(kuro->lastScene);
				if (kuro->sceneHistory.size() > 30) // a fixed cap, plenty for one stream
					kuro->sceneHistory.removeFirst();
			}
			kuro->lastScene = uuid;
		}
	}
		[[fallthrough]];
	case OBS_FRONTEND_EVENT_PREVIEW_SCENE_CHANGED:
	case OBS_FRONTEND_EVENT_STUDIO_MODE_ENABLED:
	case OBS_FRONTEND_EVENT_STUDIO_MODE_DISABLED:
		emit kuro->marksChanged();
		break;
	case OBS_FRONTEND_EVENT_THEME_CHANGED:
		emit kuro->scenesChanged(); // icons come from the theme
		break;
	case OBS_FRONTEND_EVENT_EXIT:
		kuro->exiting = true;
		kuro->colSaveTimer.stop(); // OBS saves on its own while exiting
		// libobs goes away before this object does; let go of it now.
		kuro->renameSignal.Disconnect();
		kuro->storeHotkey();
		kuro->saveCfg();
		break;
	default:
		break;
	}
}

void Kuro::onSave(obs_data_t *data, bool saving, void *self)
{
	auto *kuro = static_cast<Kuro *>(self);

	if (saving) {
		// Stored as a JSON string: obs_data arrays only hold objects, so an
		// object would silently drop arrays of UUID strings (favorites, layouts).
		// An active Emergency is saved too: the mutes it made are saved with
		// the sources, so whoever loads this collection next (after a restart,
		// a crash or a collection switch) must be able to undo them.
		QJsonObject saved = kuro->col;
		if (kuro->emergencyActive)
			saved["emergency"] = QJsonObject{{"returnTo", kuro->sceneBeforeEmergency},
							 {"muted", QJsonArray::fromStringList(kuro->mutedByEmergency)}};
		const QByteArray json = QJsonDocument(saved).toJson(QJsonDocument::Compact);
		obs_data_set_string(data, SaveJsonKey, json.constData());
		kuro->storeHotkey();
		kuro->saveCfg();
		return;
	}

	if (obs_data_has_user_value(data, SaveJsonKey)) {
		kuro->col = QJsonDocument::fromJson(obs_data_get_string(data, SaveJsonKey)).object();
	} else { // up to 1.2.0: stored as an object
		OBSDataAutoRelease object = obs_data_get_obj(data, SaveKey);
		kuro->col = object ? QJsonDocument::fromJson(obs_data_get_json(object)).object() : QJsonObject();
	}

	// Version 1.0.0 stored one group list at the top level, with each scene
	// as {"uuid": ...}. Move it into the "all scenes" dock.
	if (kuro->col.contains("groups")) {
		QJsonArray groups;
		for (const QJsonValue &old : kuro->col["groups"].toArray()) {
			QJsonArray scenes;
			for (const QJsonValue &scene : old["scenes"].toArray())
				scenes.append(scene["uuid"].toString());
			groups.append(QJsonObject{{"name", old["name"]},
						  {"collapsed", old["collapsed"]},
						  {"scenes", scenes}});
		}
		kuro->col.remove("groups");
		kuro->setDock(AllDockId, QJsonObject{{"groups", groups}});
	}
	// Saved while Emergency was on: end it now. Queued, so it runs after OBS
	// has finished loading the collection (and picked its saved scene).
	const QJsonObject emergency = kuro->col.take("emergency").toObject();
	if (!emergency.isEmpty()) {
		const QString returnTo = emergency["returnTo"].toString();
		QStringList muted;
		for (const QJsonValue &uuid : emergency["muted"].toArray())
			muted.append(uuid.toString());
		QMetaObject::invokeMethod(
			kuro,
			[kuro, returnTo, muted] {
				kuro->endEmergency(returnTo, muted);
				emit kuro->emergencyChanged();
			},
			Qt::QueuedConnection);
	}
	// The emergency scene keeps whatever it was last filled with, which may
	// point at files an older version used. Refill it now, not only when
	// Emergency is next switched on, so landing on it never shows black.
	QMetaObject::invokeMethod(
		kuro,
		[kuro] {
			OBSSourceAutoRelease existing = obs_get_source_by_name(EmergencySceneName);
			if (existing && obs_scene_from_source(existing))
				OBSSourceAutoRelease refilled = kuro->emergencyScene();
		},
		Qt::QueuedConnection);
	kuro->syncTabDocks();
	emit kuro->scenesChanged();
}

void Kuro::setTabDetached(const QString &tabId, bool detached)
{
	QJsonArray list = col["tabs"].toArray();
	for (int i = 0; i < list.size(); i++) {
		QJsonObject entry = list[i].toObject();
		if (entry["id"].toString() != tabId)
			continue;
		entry["detached"] = detached;
		list[i] = entry;
		col["tabs"] = list;
		saveCol();
		return;
	}
}

void Kuro::syncTabDocks()
{
	QStringList wanted;
	for (const QJsonValue &value : col["tabs"].toArray()) {
		const QJsonObject entry = value.toObject();
		if (!entry["detached"].toBool())
			continue;
		const QString tabId = entry["id"].toString();
		const QString dockId = TabDockPrefix + tabId;
		wanted.append(tabId);
		if (tabDocks.contains(tabId)) { // OBS keeps the title it was added with; follow renames
			if (auto *dw = window->findChild<QDockWidget *>(dockId))
				dw->setWindowTitle(entry["name"].toString());
			continue;
		}
		QWidget *content = makeSceneDock(dockId, false, window);
		addDockWidget(dockId, entry["name"].toString(), content, loaded);
		if (QWidget *dw = content->parentWidget())
			dw->installEventFilter(this);
	}
	const QStringList open = tabDocks;
	tabDocks = wanted; // before removing: a removed dock's close must not merge
	for (const QString &tabId : open) {
		if (wanted.contains(tabId))
			continue;
		// Later, never right away: the call may come from inside that very
		// dock (its "Merge" menu item), and deleting it mid-menu crashes OBS.
		const QByteArray dockId = (TabDockPrefix + tabId).toUtf8();
		QMetaObject::invokeMethod(
			this, [dockId] { obs_frontend_remove_dock(dockId.constData()); }, Qt::QueuedConnection);
	}
}

// The close button of a tab dock merges the tab back into Kuro Scenes.
bool Kuro::eventFilter(QObject *watched, QEvent *event)
{
	if (event->type() == QEvent::Close && !exiting) {
		const QString name = watched->objectName();
		const QString tabId = name.mid(int(strlen(TabDockPrefix)));
		if (name.startsWith(TabDockPrefix) && tabDocks.contains(tabId))
			// Later: merging removes this very dock, which must not happen
			// inside its own close event.
			QMetaObject::invokeMethod(
				this, [this, tabId] { setTabDetached(tabId, false); }, Qt::QueuedConnection);
	}
	return QObject::eventFilter(watched, event);
}

// Can fire on any thread, so hop to the UI thread before touching widgets.
void Kuro::onRename(void *self, calldata_t *)
{
	auto *kuro = static_cast<Kuro *>(self);
	QMetaObject::invokeMethod(kuro, [kuro] { emit kuro->scenesChanged(); }, Qt::QueuedConnection);
}
