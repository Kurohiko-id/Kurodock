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

#pragma once

#include <obs.hpp>
#include <obs-frontend-api.h>

#include <QIcon>
#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QStringList>
#include <QElapsedTimer>
#include <QTimer>
#include <QWidget>

QString T(const char *key);
QString uuidOf(obs_source_t *source);
// Small line icons drawn in code: "search", "stop", "sync", "monitor",
// "chevron", "star", "star-filled", "plus", "eye", "eye-off", "back".
QIcon glyph(const QString &name, const QColor &color, int size = 16);

// One dock each. The classes live in their .cpp files; nothing outside needs
// more than the widget.
QWidget *makeSceneDock(const QString &dockId, bool allScenes, QWidget *parent);

// The user's own tabs in the Kuro Scenes dock; index counts in col["tabs"].
void addSceneTab(const QString &name, const QString &firstScene = {});
void renameSceneTab(int index, const QString &name);
void removeSceneTab(int index);
QWidget *makeBarDock(QWidget *parent);
QWidget *makeNotesDock(QWidget *parent);
void showSettingsDialog(QWidget *parent);

// Shared state and actions behind every dock.
//
// cfg: global settings, stored in plugin_config/kuro-scenes/config.json.
// col: data that belongs to the current scene collection (which scenes sit in
//      which dock and group, scene colors), stored inside the collection.
class Kuro : public QObject {
	Q_OBJECT

public:
	static constexpr const char *AllDockId = "kuro-scenes-dock";
	static constexpr const char *BarDockId = "kuro-bar-dock";
	static constexpr const char *NotesDockId = "kuro-notes-dock";

	static void create(QWidget *mainWindow);
	static Kuro *get();

	QJsonObject cfg;
	QJsonObject col;

	bool opt(const char *key) const { return cfg[key].toBool(true); }
	bool kuroTheme() const { return cfg["theme"].toString("kuro") == "kuro"; }
	void saveCfg();
	void saveCfgSoon(); // for per-keystroke edits such as notes
	void saveCol();
	void settingsEdited(); // save + tell every dock to restyle
	static QString configDir();

	QJsonObject dock(const QString &id) const;
	void setDock(const QString &id, const QJsonObject &data);

	// A user tab can be shown as its own OBS dock ("kuro-tab-<tab id>")
	// instead of in the Kuro Scenes tab bar. Closing that dock merges it back.
	static constexpr const char *TabDockPrefix = "kuro-tab-";
	void setTabDetached(const QString &tabId, bool detached);
	void syncTabDocks(); // opens/closes tab docks to match col["tabs"]

	void activateScene(obs_source_t *scene, bool doubleClick);
	void toggleEmergency();
	QString emergencyMode() const;
	bool emergencyOn() const { return emergencyActive; }
	void refreshBrowsers();
	// Back to the program scene before the current one. The emergency scene
	// is never remembered, so this never lands on it with Emergency off; from
	// Emergency it goes to the scene before it, which ends Emergency.
	void goBack();
	QString previousSceneName() const;

	static constexpr int LayoutSlots = 4;
	bool hasLayout(int slot) const;
	void saveLayout(int slot);
	void restoreLayout(int slot);
	void clearLayout(int slot);
	void showDock(const char *id);
	void style(QWidget *root) const;
	QIcon icon(const char *mainWindowProperty) const;
	QWidget *mainWindow() const { return window; }

signals:
	void scenesChanged();   // scene list, names, groups or colors changed
	void marksChanged();    // program/preview scene or studio mode changed
	void settingsChanged(); // theme or display toggles changed
	void emergencyChanged();
	void layoutsChanged();

private:
	explicit Kuro(QWidget *mainWindow);
	~Kuro() override;

	static void onEvent(enum obs_frontend_event event, void *self);
	static void onSave(obs_data_t *data, bool saving, void *self);
	static void onRename(void *self, calldata_t *cd);

	void addDockWidget(const QString &id, const QString &title, QWidget *widget, bool show);
	bool eventFilter(QObject *watched, QEvent *event) override;
	OBSSourceAutoRelease emergencyScene();
	void endEmergency(QString returnTo, QStringList muted);
	void storeHotkey();

	QWidget *window;
	QTimer saveTimer;
	QTimer colSaveTimer; // see saveCol()
	OBSSignal renameSignal;
	obs_hotkey_id hotkey = OBS_INVALID_HOTKEY_ID;
	bool emergencyActive = false;
	QString sceneBeforeEmergency;
	QStringList mutedByEmergency;
	QString lastScene;     // program scene now (UUID), emergency scene excluded
	QStringList sceneHistory; // scenes before it, oldest first (see goBack())
	QString leftScene;        // the scene goBack() just left
	QElapsedTimer backPressed;
	QString backTarget() const;
	QStringList tabDocks;   // ids of the tabs that have a dock open
	bool loaded = false;    // OBS finished starting up
	bool exiting = false;   // OBS is shutting down: closing docks merges nothing
};
