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

#include <QApplication>
#include <QDateTime>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLineEdit>
#include <QMap>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QScopeGuard>
#include <QScrollBar>
#include <QSet>
#include <QMouseEvent>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>

#include <algorithm>
#include <functional>

namespace {

constexpr int UuidRole = Qt::UserRole;          // scene rows: scene UUID
constexpr int GroupRole = Qt::UserRole + 1;     // group rows: group name
constexpr int SourceRole = Qt::UserRole + 2;    // source search rows: source UUID ("" on the header)
constexpr int ColorRole = Qt::UserRole + 3;     // scene rows: QColor background
constexpr int TagRole = Qt::UserRole + 4;       // scene rows: 1 = program, 2 = preview
constexpr int CountRole = Qt::UserRole + 5;     // source rows: "3 scenes"
constexpr int ScenesRole = Qt::UserRole + 6;    // source rows: UUIDs of the scenes using it
constexpr int CollapsedRole = Qt::UserRole + 7; // group rows: saved collapsed state
constexpr int StarRole = Qt::UserRole + 8;      // scene rows in the main dock: 1 = not a favorite, 2 = favorite
constexpr int HintRole = Qt::UserRole + 9;      // the "no favorites yet" row

const struct {
	const char *key;
	const char *hex;
} SceneColors[] = {{"Color.Red", "#7a2a2a"},    {"Color.Orange", "#7a4a1c"}, {"Color.Yellow", "#6b5a12"},
		   {"Color.Green", "#2c5e34"},  {"Color.Teal", "#1f5a57"},   {"Color.Blue", "#26467a"},
		   {"Color.Purple", "#4a2d6b"}, {"Color.Pink", "#7a2d5c"}};

const QColor KuroText(0xe6, 0xe8, 0xec);
const QColor KuroMuted(0xa3, 0xa9, 0xb8);
const QColor KuroAccent(0x7d, 0xa2, 0xff);
const QColor StarColor(0xf5, 0xc5, 0x42);
constexpr int StarZone = 28; // clickable width at the right end of a row

bool isGroup(const QTreeWidgetItem *item)
{
	return item->data(0, GroupRole).isValid();
}

bool isScene(const QTreeWidgetItem *item)
{
	return item->data(0, UuidRole).isValid();
}

bool isSource(const QTreeWidgetItem *item)
{
	return !item->data(0, SourceRole).toString().isEmpty();
}

QStringList toStringList(const QJsonValue &array)
{
	QStringList list;
	for (const QJsonValue value : array.toArray())
		list.append(value.toString());
	return list;
}

OBSSourceAutoRelease sourceByUuid(const QString &uuid)
{
	return obs_get_source_by_uuid(uuid.toUtf8().constData());
}

// A dock's layout is an ordered JSON array. Each entry is either a scene UUID
// (a scene outside any group) or a group {"name", "collapsed", "scenes"}.
QJsonArray layoutOf(const QJsonObject &dock)
{
	if (dock.contains("layout"))
		return dock["layout"].toArray();

	// Version 1.1.0 kept groups and ungrouped scenes in separate lists.
	QJsonArray layout;
	QSet<QString> grouped;
	for (const QJsonValue group : dock["groups"].toArray()) {
		layout.append(group);
		for (const QString &uuid : toStringList(group.toObject()["scenes"]))
			grouped.insert(uuid);
	}
	for (const QString &uuid : toStringList(dock["scenes"])) {
		if (!grouped.contains(uuid))
			layout.append(uuid);
	}
	return layout;
}

const char *iconProperty(obs_source_t *source)
{
	switch (obs_source_get_icon_type(obs_source_get_id(source))) {
	case OBS_ICON_TYPE_IMAGE:
		return "imageIcon";
	case OBS_ICON_TYPE_COLOR:
		return "colorIcon";
	case OBS_ICON_TYPE_SLIDESHOW:
		return "slideshowIcon";
	case OBS_ICON_TYPE_AUDIO_INPUT:
		return "audioInputIcon";
	case OBS_ICON_TYPE_AUDIO_OUTPUT:
		return "audioOutputIcon";
	case OBS_ICON_TYPE_DESKTOP_CAPTURE:
		return "desktopCapIcon";
	case OBS_ICON_TYPE_WINDOW_CAPTURE:
		return "windowCapIcon";
	case OBS_ICON_TYPE_GAME_CAPTURE:
		return "gameCapIcon";
	case OBS_ICON_TYPE_CAMERA:
		return "cameraIcon";
	case OBS_ICON_TYPE_TEXT:
		return "textIcon";
	case OBS_ICON_TYPE_MEDIA:
		return "mediaIcon";
	case OBS_ICON_TYPE_BROWSER:
		return "browserIcon";
	case OBS_ICON_TYPE_PROCESS_AUDIO_OUTPUT:
		return "audioProcessOutputIcon";
	default:
		return "defaultIcon";
	}
}

// A source matching the search, with every scene that uses it.
struct SourceHit {
	QString uuid;
	QString name;
	const char *icon = "defaultIcon";
	QStringList scenes;
};

struct SourceSearch {
	QString query;
	QString sceneUuid;
	QMap<QString, SourceHit> hits;
};

bool collectSources(obs_scene_t *, obs_sceneitem_t *item, void *param)
{
	auto *search = static_cast<SourceSearch *>(param);
	if (obs_sceneitem_is_group(item)) {
		obs_sceneitem_group_enum_items(item, collectSources, param);
		return true;
	}
	obs_source_t *source = obs_sceneitem_get_source(item);
	if (obs_source_is_scene(source)) // nested scenes already show up as scenes
		return true;
	// Matches the name or the source type ("Browser", "browser_source"), so
	// "browser" also finds every browser source whatever it is called.
	const QString name = QString::fromUtf8(obs_source_get_name(source));
	const char *type = obs_source_get_id(source);
	if (!name.contains(search->query, Qt::CaseInsensitive) &&
	    !QString::fromUtf8(obs_source_get_display_name(type)).contains(search->query, Qt::CaseInsensitive) &&
	    !QString::fromUtf8(type).contains(search->query, Qt::CaseInsensitive))
		return true;
	SourceHit &hit = search->hits[uuidOf(source)];
	hit.uuid = uuidOf(source);
	hit.name = name;
	hit.icon = iconProperty(source);
	if (!hit.scenes.contains(search->sceneUuid))
		hit.scenes.append(search->sceneUuid);
	return true;
}

QList<SourceHit> findSources(const QString &query)
{
	SourceSearch search;
	search.query = query;
	obs_frontend_source_list list = {};
	obs_frontend_get_scenes(&list);
	for (size_t i = 0; i < list.sources.num; i++) {
		search.sceneUuid = uuidOf(list.sources.array[i]);
		obs_scene_enum_items(obs_scene_from_source(list.sources.array[i]), collectSources, &search);
	}
	obs_frontend_source_list_free(&list);

	QList<SourceHit> hits = search.hits.values();
	std::sort(hits.begin(), hits.end(),
		  [](const SourceHit &a, const SourceHit &b) { return a.name.localeAwareCompare(b.name) < 0; });
	return hits;
}

QJsonArray layoutWithout(const QJsonArray &layout, const QString &uuid)
{
	QJsonArray result;
	for (const QJsonValue entry : layout) {
		if (entry.isString()) {
			if (entry.toString() != uuid)
				result.append(entry);
			continue;
		}
		QJsonObject group = entry.toObject();
		QStringList scenes = toStringList(group["scenes"]);
		scenes.removeAll(uuid);
		group["scenes"] = QJsonArray::fromStringList(scenes);
		result.append(group);
	}
	return result;
}

// The main dock's tabs after "All": 1 is Favorites (a flat list of scene
// UUIDs), 2 and up the user's own tabs (col["tabs"] = [{id, name, scenes,
// detached}], where scenes is a layout like All's: UUIDs and groups). They
// belong to the scene collection, like groups and colors.
QJsonArray tabLayout(int tab)
{
	const QJsonObject &col = Kuro::get()->col;
	if (tab == 1)
		return col["favorites"].toArray();
	return col["tabs"].toArray()[tab - 2].toObject()["scenes"].toArray();
}

void setTabLayout(int tab, const QJsonArray &layout)
{
	QJsonObject &col = Kuro::get()->col;
	if (tab == 1) {
		col["favorites"] = layout;
		return;
	}
	QJsonArray list = col["tabs"].toArray();
	QJsonObject entry = list[tab - 2].toObject();
	entry["scenes"] = layout;
	list[tab - 2] = entry;
	col["tabs"] = list;
}

// Every scene in a tab, groups flattened.
QStringList tabScenes(int tab)
{
	QStringList scenes;
	for (const QJsonValue entry : tabLayout(tab))
		scenes += entry.isString() ? QStringList{entry.toString()} : toStringList(entry.toObject()["scenes"]);
	return scenes;
}

} // namespace

void addSceneTab(const QString &name, const QString &firstScene)
{
	Kuro *kuro = Kuro::get();
	QJsonArray list = kuro->col["tabs"].toArray();
	list.append(QJsonObject{{"id", QString::number(QDateTime::currentMSecsSinceEpoch())},
				{"name", name},
				{"scenes", firstScene.isEmpty() ? QJsonArray() : QJsonArray{firstScene}}});
	kuro->col["tabs"] = list;
	kuro->cfg["sceneTab"] = int(list.size()) + 1; // open the new tab
	kuro->saveCfgSoon();
	kuro->saveCol(); // rebuilds the dock, which adds the tab
}

void renameSceneTab(int index, const QString &name)
{
	Kuro *kuro = Kuro::get();
	QJsonArray list = kuro->col["tabs"].toArray();
	if (index < 0 || index >= list.size())
		return;
	QJsonObject entry = list[index].toObject();
	entry["name"] = name;
	list[index] = entry;
	kuro->col["tabs"] = list;
	kuro->saveCol();
}

// Only the tab goes; its scenes stay in OBS and in All.
void removeSceneTab(int index)
{
	Kuro *kuro = Kuro::get();
	QJsonArray list = kuro->col["tabs"].toArray();
	if (index < 0 || index >= list.size())
		return;
	list.removeAt(index);
	kuro->col["tabs"] = list;
	const int bar = index + 2, current = kuro->cfg["sceneTab"].toInt();
	kuro->cfg["sceneTab"] = current == bar ? 0 : current > bar ? current - 1 : current;
	kuro->saveCfgSoon();
	kuro->saveCol();
}

namespace {

// Shows the user tab at index (in col["tabs"]) as its own dock.
void detachSceneTab(int index)
{
	Kuro *kuro = Kuro::get();
	QJsonArray list = kuro->col["tabs"].toArray();
	if (index < 0 || index >= list.size())
		return;
	QJsonObject entry = list[index].toObject();
	if (entry["id"].toString().isEmpty()) // tabs made before ids existed
		entry["id"] = QString::number(QDateTime::currentMSecsSinceEpoch());
	list[index] = entry;
	kuro->col["tabs"] = list;
	if (kuro->cfg["sceneTab"].toInt() == index + 2) {
		kuro->cfg["sceneTab"] = 0;
		kuro->saveCfgSoon();
	}
	kuro->setTabDetached(entry["id"].toString(), true); // saves, opens the dock
}

void toggleInTab(int tab, const QString &uuid)
{
	QJsonArray layout = tabLayout(tab);
	if (tabScenes(tab).contains(uuid))
		layout = layoutWithout(layout, uuid);
	else
		layout.append(uuid);
	setTabLayout(tab, layout);
	Kuro::get()->saveCol();
}

// Paints rows itself, so scene colors and the PROGRAM/PREVIEW tags look the
// same under any OBS theme. Under the OBS theme, group rows and the source
// header keep the theme's own look; under the Kuro theme every row is drawn
// here, chevrons included.
class RowDelegate : public QStyledItemDelegate {
public:
	using QStyledItemDelegate::QStyledItemDelegate;

	QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override
	{
		QSize size = QStyledItemDelegate::sizeHint(option, index);
		size.setHeight(index.data(UuidRole).isValid() || !index.data(SourceRole).toString().isEmpty() ? 32
													      : 30);
		return size;
	}

	void paint(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const override
	{
		const bool kuro = Kuro::get()->kuroTheme();
		const bool source = !index.data(SourceRole).toString().isEmpty();
		const bool scene = index.data(UuidRole).isValid();
		if (!scene && !source) {
			paintHeader(p, option, index);
			return;
		}

		QStyleOptionViewItem o = option;
		initStyleOption(&o, index);
		const bool selected = o.state & QStyle::State_Selected;
		const QColor accent = kuro ? KuroAccent : o.palette.color(QPalette::Highlight);
		const QColor color = index.data(ColorRole).value<QColor>();
		QColor text = kuro ? KuroText : o.palette.color(QPalette::Text);
		QColor fill;
		if (selected) {
			fill = accent;
			fill.setAlpha(45);
		} else if (o.state & QStyle::State_MouseOver) {
			fill = text;
			fill.setAlpha(20);
		}

		const QRectF row = QRectF(o.rect).adjusted(0.5, 2, -2.5, -2);
		const qreal radius = kuro ? 4 : 2;
		p->save();
		p->setRenderHint(QPainter::Antialiasing);
		if (fill.isValid()) {
			p->setPen(Qt::NoPen);
			p->setBrush(fill);
			p->drawRoundedRect(row, radius, radius);
		}
		const int middle = o.rect.center().y();
		// Scene color: a short bar at the left edge; text keeps the theme color.
		// Colors picked for the old full-row fill are often dark or dull: show
		// the bar bright and saturated so it reads on a dark dock. Greys stay grey.
		if (color.isValid()) {
			const QColor hsl = color.toHsl();
			const float s = hsl.hslHue() < 0 ? 0 : std::max(hsl.hslSaturationF(), 0.65f);
			const float l = std::clamp(hsl.lightnessF(), 0.55f, 0.68f);
			p->setPen(Qt::NoPen);
			p->setBrush(QColor::fromHslF(std::max(hsl.hslHueF(), 0.0f), s, l));
			p->drawRoundedRect(QRectF(o.rect.left() + 5, middle - 8, 4, 16), 2, 2);
		}
		int left = o.rect.left() + 16;
		int right = o.rect.right() - 8;
		if (!o.icon.isNull()) {
			o.icon.paint(p, QRect(left, middle - 8, 16, 16));
			left += 24;
		}

		// An empty star only shows on hover or selection; a filled one always.
		const int star = index.data(StarRole).toInt();
		if (star == 2 || (star && (selected || (o.state & QStyle::State_MouseOver)))) {
			QColor outline = text;
			outline.setAlpha(110);
			glyph(star == 2 ? "star-filled" : "star", star == 2 ? StarColor : outline, 14)
				.paint(p, QRect(right - 14, middle - 7, 14, 14));
			right -= 22;
		}

		QFont small = o.font;
		if (small.pointSizeF() > 0)
			small.setPointSizeF(small.pointSizeF() * 0.8);
		const int tag = index.data(TagRole).toInt();
		const QString count = index.data(CountRole).toString();
		if (tag) {
			const QString label = tag == 1 ? QStringLiteral("PROGRAM") : QStringLiteral("PREVIEW");
			small.setBold(true);
			const int width = QFontMetrics(small).horizontalAdvance(label) + 12;
			const QRectF pill(right - width, middle - 8, width, 17);
			p->setPen(Qt::NoPen);
			p->setBrush(tag == 1 ? QColor(0xc6, 0x2f, 0x2f) : QColor(0xbf, 0xe8, 0xc6));
			p->drawRoundedRect(pill, 3, 3);
			p->setFont(small);
			p->setPen(tag == 1 ? QColor(Qt::white) : QColor(0x10, 0x30, 0x1a));
			p->drawText(pill, Qt::AlignCenter, label);
			right = (int)pill.left() - 6;
		} else if (!count.isEmpty()) {
			const int width = QFontMetrics(small).horizontalAdvance(count);
			QColor muted = text;
			muted.setAlpha(170);
			p->setFont(small);
			p->setPen(muted);
			p->drawText(QRect(right - width, o.rect.top(), width, o.rect.height()), Qt::AlignVCenter,
				    count);
			right -= width + 8;
		}

		QFont font = o.font;
		font.setBold(false); // some themes bold the selected row
		p->setFont(font);
		p->setPen(text);
		const QRect textRect(left, o.rect.top(), std::max(0, right - left), o.rect.height());
		p->drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft,
			    QFontMetrics(font).elidedText(o.text, Qt::ElideRight, textRect.width()));
		p->restore();
	}

private:
	// Group rows and the "SOURCES" header: small muted capitals, in any theme.
	// A group is selectable only so it can be dragged; selection is not shown.
	void paintHeader(QPainter *p, const QStyleOptionViewItem &option, const QModelIndex &index) const
	{
		QStyleOptionViewItem o = option;
		initStyleOption(&o, index);
		QColor muted = KuroMuted;
		if (!Kuro::get()->kuroTheme()) {
			muted = o.palette.color(QPalette::Text);
			muted.setAlpha(140);
		}
		p->save();
		p->setRenderHint(QPainter::Antialiasing);
		int left = o.rect.left() + 6;
		const int middle = o.rect.center().y() + 2; // sits closer to the rows below it
		QFont font = o.font;
		font.setBold(false);
		font.setCapitalization(QFont::AllUppercase);
		font.setLetterSpacing(QFont::AbsoluteSpacing, 1);
		if (font.pointSizeF() > 0)
			font.setPointSizeF(font.pointSizeF() * 0.8);
		if (index.data(GroupRole).isValid()) {
			auto *view = qobject_cast<const QTreeView *>(o.widget);
			const bool open = view && view->isExpanded(index);
			p->save();
			p->translate(left + 4, middle);
			p->rotate(open ? 90 : 0);
			glyph("chevron", muted, 10).paint(p, QRect(-5, -5, 10, 10));
			p->restore();
			left += 14;
		}
		p->setFont(font);
		p->setPen(muted);
		const QRect textRect(left, middle - o.rect.height() / 2, o.rect.right() - left, o.rect.height());
		p->drawText(textRect, Qt::AlignVCenter,
			    QFontMetrics(font).elidedText(o.text, Qt::ElideRight, textRect.width()));
		p->restore();
	}
};

// Drag and drop: scenes can be reordered and dropped into or out of groups;
// groups can be reordered but never nested.
class SceneTree : public QTreeWidget {
public:
	using QTreeWidget::QTreeWidget;
	std::function<void()> onDrop;
	std::function<void(QTreeWidgetItem *)> onStar;

protected:
	bool onStarZone(const QPoint &pos, QTreeWidgetItem *item) const
	{
		return item && item->data(0, StarRole).toInt() && pos.x() >= visualItemRect(item).right() - StarZone;
	}

	void mousePressEvent(QMouseEvent *event) override
	{
		const QPoint pos = event->position().toPoint();
		QTreeWidgetItem *item = itemAt(pos);
		if (event->button() == Qt::LeftButton && onStar && onStarZone(pos, item)) {
			onStar(item);
			event->accept();
			return;
		}
		QTreeWidget::mousePressEvent(event);
	}

	// The second press of a fast double click on the star toggles it again,
	// instead of switching Program.
	void mouseDoubleClickEvent(QMouseEvent *event) override
	{
		const QPoint pos = event->position().toPoint();
		if (onStarZone(pos, itemAt(pos))) {
			mousePressEvent(event);
			return;
		}
		QTreeWidget::mouseDoubleClickEvent(event);
	}

	void dropEvent(QDropEvent *event) override
	{
		QTreeWidgetItem *dragged = currentItem();
		QTreeWidgetItem *target = itemAt(event->position().toPoint());
		if (dragged && isGroup(dragged) && target && (dropIndicatorPosition() == OnItem || target->parent())) {
			event->ignore();
			return;
		}
		QTreeWidget::dropEvent(event);
		if (onDrop)
			onDrop();
	}
};

// Lists scenes, optionally sorted into user-made groups, with a search box
// that also finds sources. The "all scenes" dock shows every scene; any other
// dock shows only the scenes the user added to it. Everything is keyed by
// scene UUID, so renaming a scene keeps it where it is.
class SceneDock : public QWidget {
public:
	SceneDock(const QString &dockId, bool allScenes, QWidget *parent);

private:
	void restyle();
	void store(bool save = true);
	void rebuild();
	void applyFilter();
	void updateMarks();
	void activate(QTreeWidgetItem *item, bool doubleClick);
	void showMenu(const QPoint &pos);
	void showSourceMenu(const QString &sourceUuid, const QStringList &sceneUuids);
	QTreeWidgetItem *makeGroup(const QString &name, bool collapsed, int at);
	void moveScene(QTreeWidgetItem *item, QTreeWidgetItem *group);
	QString askName(const QString &title, const QString &initial = {}, const QString &label = {});
	void addScene(const QString &copyOf = {});
	void renameScene(const QString &uuid);
	bool nameTaken(const QString &name, const QString &title);
	void syncTabs();
	void showTabMenu(int index);
	// Index as in the main tab bar: 0 All, 1 Favorites, 2+ user tabs. A
	// detached tab's dock looks its tab up by id (-1 once it is gone).
	int tab() const
	{
		if (tabs)
			return tabs->currentIndex();
		const QJsonArray list = Kuro::get()->col["tabs"].toArray();
		for (int i = 0; i < list.size(); i++) {
			if (list[i].toObject()["id"].toString() == tabId)
				return i + 2;
		}
		return -1;
	}
	bool favoritesView() const { return all && tab() == 1; } // a flat list
	bool tabView() const { return !all || tab() >= 2; }      // a user tab: scenes and groups

	const QString id;
	const bool all;          // the Kuro Scenes dock; otherwise a detached tab's dock
	const QString tabId;     // detached tab's dock only
	QTabBar *tabs = nullptr; // main dock only: All, Favorites, user tabs
	QLineEdit *search;
	QAction *searchIcon = nullptr;
	SceneTree *tree;
	QElapsedTimer lastDoubleClick;
	QTimer rebuildTimer; // one rebuild for a burst of scenesChanged
	QTimer searchTimer;  // filter once typing pauses
};

SceneDock::SceneDock(const QString &dockId, bool allScenes, QWidget *parent)
	: QWidget(parent),
	  id(dockId),
	  all(allScenes),
	  tabId(allScenes ? QString() : dockId.mid(int(strlen(Kuro::TabDockPrefix)))),
	  search(new QLineEdit(this)),
	  tree(new SceneTree(this))
{
	Kuro *kuro = Kuro::get();

	search->setPlaceholderText(T("Search"));
	search->setClearButtonEnabled(true);

	tree->setHeaderHidden(true);
	tree->setIndentation(16);
	tree->setExpandsOnDoubleClick(false);
	tree->setMouseTracking(true);
	tree->setItemDelegate(new RowDelegate(tree));
	tree->setContextMenuPolicy(Qt::CustomContextMenu);
	tree->setSelectionMode(QAbstractItemView::SingleSelection);
	tree->setDragDropMode(QAbstractItemView::InternalMove);
	tree->setDefaultDropAction(Qt::MoveAction);
	tree->onDrop = [this] {
		store();
	};
	tree->onStar = [](QTreeWidgetItem *item) {
		toggleInTab(1, item->data(0, UuidRole).toString());
	};

	auto *layout = new QVBoxLayout(this);
	layout->setContentsMargins(6, 6, 6, 6);
	layout->setSpacing(6);
	if (all) {
		// A plain, unstyled QTabBar: the OBS theme draws it exactly like the
		// tabs of its own tabbed docks. Tabs size to their content, left-aligned.
		tabs = new QTabBar(this);
		tabs->setExpanding(false);
		tabs->setDrawBase(false);
		tabs->addTab(T("Tab.All"));
		// The star is text, not an icon: Qt left-aligns an icon in an empty
		// tab, while text is centered.
		tabs->addTab(QString(QChar(0x2605))); // ★
		tabs->setTabTextColor(1, StarColor);
		// OBS themes give every tab min-width 50px, too wide for one star.
		// Only these two properties are overridden; the rest stays themed.
		tabs->setStyleSheet("QTabBar::tab { min-width: 0; padding-left: 14px; padding-right: 14px; }");
		tabs->setTabToolTip(1, T("Tab.Favorites"));
		// Right-click on a tab or the empty bar beside the tabs: new / rename / delete.
		// The bar spans the dock's width so that empty part is clickable too.
		tabs->setContextMenuPolicy(Qt::CustomContextMenu);
		layout->addWidget(tabs);
		syncTabs();
		connect(tabs, &QTabBar::currentChanged, this, [this](int index) {
			Kuro::get()->cfg["sceneTab"] = index;
			Kuro::get()->saveCfgSoon();
			rebuild();
		});
		connect(tabs, &QTabBar::customContextMenuRequested, this,
			[this](const QPoint &pos) { showTabMenu(tabs->tabAt(pos)); });
	}
	layout->addWidget(search);
	layout->addWidget(tree);

	searchTimer.setSingleShot(true);
	searchTimer.setInterval(150);
	connect(&searchTimer, &QTimer::timeout, this, &SceneDock::applyFilter);
	connect(search, &QLineEdit::textChanged, this, [this] { searchTimer.start(); });
	connect(search, &QLineEdit::returnPressed, this, [this] {
		if (searchTimer.isActive()) { // Enter right after typing: filter now
			searchTimer.stop();
			applyFilter();
		}
		for (QTreeWidgetItemIterator it(tree, QTreeWidgetItemIterator::NotHidden); *it; ++it) {
			if (!isScene(*it))
				continue;
			activate(*it, false);
			search->clear();
			return;
		}
	});
	connect(tree, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem *item) {
		// Qt emits a second "clicked" on the release that ends a double
		// click. Acting on it would undo what the double click just did.
		if (lastDoubleClick.isValid() && lastDoubleClick.elapsed() < QApplication::doubleClickInterval())
			return;
		activate(item, false);
	});
	connect(tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem *item) {
		lastDoubleClick.start();
		activate(item, true);
	});
	// Search expands groups with signals blocked, so this only sees the user.
	auto remember = [this](QTreeWidgetItem *item) {
		if (!isGroup(item))
			return;
		item->setData(0, CollapsedRole, !item->isExpanded());
		store(false); // written with the next OBS save; not worth a save of its own
	};
	connect(tree, &QTreeWidget::itemExpanded, this, remember);
	connect(tree, &QTreeWidget::itemCollapsed, this, remember);
	connect(tree, &QTreeWidget::customContextMenuRequested, this, &SceneDock::showMenu);

	// One OBS action can emit scenesChanged several times in a row (save,
	// scene list, rename): rebuild once, after the burst.
	rebuildTimer.setSingleShot(true);
	rebuildTimer.setInterval(0);
	connect(&rebuildTimer, &QTimer::timeout, this, &SceneDock::rebuild);
	connect(kuro, &Kuro::scenesChanged, this, [this] { rebuildTimer.start(); });
	connect(kuro, &Kuro::marksChanged, this, &SceneDock::updateMarks);
	connect(kuro, &Kuro::settingsChanged, this, &SceneDock::restyle);

	restyle();
	rebuild();
}

void SceneDock::restyle()
{
	Kuro *kuro = Kuro::get();
	kuro->style(this);
	const bool k = kuro->kuroTheme();
	const QColor iconColor = k ? KuroMuted : palette().color(QPalette::Text);
	if (searchIcon)
		search->removeAction(searchIcon);
	searchIcon = search->addAction(glyph("search", iconColor), QLineEdit::LeadingPosition);
	search->setFixedHeight(32);   // same height in every dock and theme
	tree->setRootIsDecorated(!k); // the Kuro theme draws its own chevrons
	tree->viewport()->update();
}

// Reads the tree back into the dock's layout and, by default, saves it.
void SceneDock::store(bool save)
{
	Kuro *kuro = Kuro::get();
	if (favoritesView()) { // a drag in Favorites reorders the favorites
		// Only reorders: scenes missing from the tree (not loaded yet, an
		// empty tree) are kept. Removing is toggleInTab's job.
		const QStringList old = tabScenes(1);
		QStringList order;
		for (int i = 0; i < tree->topLevelItemCount(); i++) {
			const QString uuid = tree->topLevelItem(i)->data(0, UuidRole).toString();
			if (isScene(tree->topLevelItem(i)) && old.contains(uuid))
				order.append(uuid);
		}
		for (const QString &uuid : old) {
			if (!order.contains(uuid))
				order.append(uuid);
		}
		setTabLayout(1, QJsonArray::fromStringList(order));
		if (save)
			kuro->saveCol();
		return;
	}
	if (tabView() && tab() < 2) // a detached tab that was just deleted
		return;

	QJsonArray layout;
	for (int i = 0; i < tree->topLevelItemCount(); i++) {
		QTreeWidgetItem *top = tree->topLevelItem(i);
		if (isScene(top)) {
			layout.append(top->data(0, UuidRole).toString());
		} else if (isGroup(top)) {
			QStringList scenes;
			for (int c = 0; c < top->childCount(); c++) {
				if (isScene(top->child(c)))
					scenes.append(top->child(c)->data(0, UuidRole).toString());
			}
			layout.append(QJsonObject{{"name", top->data(0, GroupRole).toString()},
						  {"collapsed", top->data(0, CollapsedRole).toBool()},
						  {"scenes", QJsonArray::fromStringList(scenes)}});
		}
	}
	if (tabView())
		setTabLayout(tab(), layout);
	else
		kuro->setDock(id, QJsonObject{{"layout", layout}});
	if (save)
		kuro->saveCol(); // also makes every dock rebuild
}

QTreeWidgetItem *SceneDock::makeGroup(const QString &name, bool collapsed, int at)
{
	auto *item = new QTreeWidgetItem;
	item->setText(0, name);
	item->setData(0, GroupRole, name);
	item->setData(0, CollapsedRole, collapsed);
	// Selectable on purpose: Qt only drags rows that can be selected. The
	// delegate never paints the selection of a group.
	item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled);
	tree->insertTopLevelItem(at < 0 ? tree->topLevelItemCount() : at, item);
	return item;
}

// Brings the user tabs in line with the collection, then reopens the saved tab.
void SceneDock::syncTabs()
{
	if (!tabs)
		return;
	Kuro *kuro = Kuro::get();
	QSignalBlocker blocker(tabs);
	while (tabs->count() > 2)
		tabs->removeTab(2);
	// Detached tabs stay in the bar, hidden, so every index keeps its meaning
	// and a merged tab comes back where it was.
	for (const QJsonValue entry : kuro->col["tabs"].toArray()) {
		const int at = tabs->addTab(entry.toObject()["name"].toString());
		tabs->setTabVisible(at, !entry.toObject()["detached"].toBool());
	}
	int current = std::clamp(kuro->cfg["sceneTab"].toInt(), 0, tabs->count() - 1);
	if (!tabs->isTabVisible(current))
		current = 0;
	tabs->setCurrentIndex(current);
}

void SceneDock::showTabMenu(int index)
{
	QMenu menu(this);
	menu.addAction(T("Tab.New"), this, [this] {
		const QString name = askName(T("Tab.New"));
		if (!name.isEmpty())
			addSceneTab(name);
	});
	if (index >= 2) { // All and Favorites are fixed
		const QString current = tabs->tabText(index);
		menu.addAction(T("Tab.Rename"), this, [this, index, current] {
			const QString name = askName(T("Tab.Rename"), current);
			if (!name.isEmpty())
				renameSceneTab(index - 2, name);
		});
		menu.addAction(T("Tab.Detach"), this, [index] { detachSceneTab(index - 2); });
		menu.addAction(T("Tab.Delete"), this, [index] { removeSceneTab(index - 2); });
	}
	menu.addSeparator();
	menu.addAction(T("Settings.Open"), this, [this] { showSettingsDialog(this); });
	menu.exec(QCursor::pos());
}

void SceneDock::rebuild()
{
	rebuildTimer.stop(); // a direct rebuild covers a pending one
	syncTabs();
	// Rebuilt without painting in between, and back at the same scroll spot.
	QSignalBlocker blocker(tree);
	const int scroll = tree->verticalScrollBar()->value();
	tree->setUpdatesEnabled(false);
	const auto done = qScopeGuard([this, scroll] {
		applyFilter();
		updateMarks();
		tree->verticalScrollBar()->setValue(scroll);
		tree->setUpdatesEnabled(true);
	});
	Kuro *kuro = Kuro::get();
	const QJsonArray layout = tabView() ? tabLayout(tab()) : layoutOf(kuro->dock(id));
	const bool k = kuro->kuroTheme();
	const QIcon sceneIcon = !kuro->opt("showIcons") ? QIcon()
				: k                     ? glyph("monitor", KuroText)
							: kuro->icon("sceneIcon");
	const QJsonObject colors = kuro->opt("showColors") ? kuro->col["colors"].toObject() : QJsonObject();

	QMap<QString, QString> names; // uuid -> name, in OBS's order
	QStringList obsOrder;
	obs_frontend_source_list list = {};
	obs_frontend_get_scenes(&list);
	for (size_t i = 0; i < list.sources.num; i++) {
		const QString uuid = uuidOf(list.sources.array[i]);
		names.insert(uuid, QString::fromUtf8(obs_source_get_name(list.sources.array[i])));
		obsOrder.append(uuid);
	}
	obs_frontend_source_list_free(&list);

	tree->clear();
	const QStringList favorites = toStringList(kuro->col["favorites"]);

	QSet<QString> shown;
	auto addScene = [&](const QString &uuid, QTreeWidgetItem *parent) {
		if (!names.contains(uuid) || shown.contains(uuid))
			return;
		shown.insert(uuid);
		auto *item = new QTreeWidgetItem;
		item->setText(0, names[uuid]);
		item->setData(0, UuidRole, uuid);
		item->setIcon(0, sceneIcon);
		item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled);
		if (colors.contains(uuid))
			item->setData(0, ColorRole, QColor(colors[uuid].toString()));
		item->setData(0, StarRole, favorites.contains(uuid) ? 2 : 1);
		if (parent)
			parent->addChild(item);
		else
			tree->addTopLevelItem(item);
	};

	auto addHint = [this](const char *key) {
		auto *hint = new QTreeWidgetItem(tree);
		hint->setText(0, T(key));
		hint->setData(0, HintRole, true);
		hint->setFlags(Qt::NoItemFlags);
	};
	if (favoritesView()) {
		for (const QString &uuid : tabScenes(1))
			addScene(uuid, nullptr);
		if (shown.isEmpty())
			addHint("Tab.NoFavorites");
		return;
	}

	for (const QJsonValue entry : layout) {
		if (entry.isString()) {
			addScene(entry.toString(), nullptr);
			continue;
		}
		const QJsonObject group = entry.toObject();
		QTreeWidgetItem *item = makeGroup(group["name"].toString(), group["collapsed"].toBool(), -1);
		for (const QString &uuid : toStringList(group["scenes"]))
			addScene(uuid, item);
	}
	// All also lists scenes it has not placed yet, in OBS's order.
	if (!tabView()) {
		for (const QString &uuid : obsOrder)
			addScene(uuid, nullptr);
	} else if (tree->topLevelItemCount() == 0) {
		addHint("Tab.Empty");
	}
}

void SceneDock::applyFilter()
{
	QSignalBlocker blocker(tree); // expanding for a search must not overwrite the saved collapsed state
	const QString query = search->text().trimmed();
	// Dragging while rows are hidden would drop them in surprising places.
	tree->setDragEnabled(query.isEmpty());

	// Source results are rebuilt on every change; drop the previous ones.
	for (int i = tree->topLevelItemCount() - 1; i >= 0; i--) {
		if (tree->topLevelItem(i)->data(0, SourceRole).isValid())
			delete tree->takeTopLevelItem(i);
	}

	for (int i = 0; i < tree->topLevelItemCount(); i++) {
		QTreeWidgetItem *item = tree->topLevelItem(i);
		if (!isGroup(item)) {
			item->setHidden(!item->text(0).contains(query, Qt::CaseInsensitive));
			continue;
		}

		// A query matching the group name shows the whole group.
		const QString name = item->data(0, GroupRole).toString();
		const bool groupHit = !query.isEmpty() && name.contains(query, Qt::CaseInsensitive);
		bool any = false;
		for (int c = 0; c < item->childCount(); c++) {
			QTreeWidgetItem *child = item->child(c);
			const bool hit = groupHit || child->text(0).contains(query, Qt::CaseInsensitive);
			child->setHidden(!hit);
			any |= hit;
		}
		item->setText(0, name);
		item->setHidden(!query.isEmpty() && !any);
		item->setExpanded(query.isEmpty() ? !item->data(0, CollapsedRole).toBool() : true);
	}

	if (query.isEmpty() || !Kuro::get()->opt("searchSources"))
		return;
	const QList<SourceHit> hits = findSources(query);
	if (hits.isEmpty())
		return;

	auto *header = new QTreeWidgetItem(tree);
	header->setText(0, T("Search.Sources").arg(hits.size()));
	header->setData(0, SourceRole, QString());
	header->setFlags(Qt::NoItemFlags);
	const bool icons = Kuro::get()->opt("showIcons");
	for (const SourceHit &hit : hits) {
		auto *item = new QTreeWidgetItem(tree);
		item->setText(0, hit.name);
		if (icons)
			item->setIcon(0, Kuro::get()->icon(hit.icon));
		item->setData(0, SourceRole, hit.uuid);
		item->setData(0, ScenesRole, hit.scenes);
		item->setData(0, CountRole, T("Search.SceneCount").arg(hit.scenes.size()));
		item->setFlags(Qt::ItemIsEnabled);
	}
}

void SceneDock::updateMarks()
{
	const bool studio = obs_frontend_preview_program_mode_active();
	OBSSourceAutoRelease program = obs_frontend_get_current_scene();
	OBSSourceAutoRelease preview = studio ? obs_frontend_get_current_preview_scene() : nullptr;
	const QString programUuid = uuidOf(program);
	const QString previewUuid = uuidOf(preview);

	for (QTreeWidgetItemIterator it(tree); *it; ++it) {
		QTreeWidgetItem *item = *it;
		if (!isScene(item))
			continue;
		const QString uuid = item->data(0, UuidRole).toString();
		const bool isProgram = uuid == programUuid;
		const bool isPreview = studio && uuid == previewUuid;

		// Only touch rows whose state changes: each set repaints the row.
		// Outside studio mode the selection already marks Program.
		const int tag = !studio ? 0 : isProgram ? 1 : isPreview ? 2 : 0;
		if (item->data(0, TagRole).toInt() != tag)
			item->setData(0, TagRole, tag);
		// The highlighted row is the scene a click last targeted.
		const bool select = studio ? isPreview : isProgram;
		if (item->isSelected() != select)
			item->setSelected(select);
	}
}

void SceneDock::activate(QTreeWidgetItem *item, bool doubleClick)
{
	if (!item)
		return;
	if (isGroup(item)) {
		if (!doubleClick)
			item->setExpanded(!item->isExpanded());
	} else if (isSource(item)) {
		if (!doubleClick)
			showSourceMenu(item->data(0, SourceRole).toString(), item->data(0, ScenesRole).toStringList());
	} else if (isScene(item)) {
		OBSSourceAutoRelease scene = sourceByUuid(item->data(0, UuidRole).toString());
		Kuro::get()->activateScene(scene, doubleClick);
	}
}

// Lists every scene that uses a source. Picking one goes to that scene and
// selects the source there.
void SceneDock::showSourceMenu(const QString &sourceUuid, const QStringList &sceneUuids)
{
	QMenu menu(this);
	menu.addAction(T("Search.FoundIn").arg(sceneUuids.size()))->setEnabled(false);
	for (const QString &sceneUuid : sceneUuids) {
		OBSSourceAutoRelease scene = sourceByUuid(sceneUuid);
		if (!scene)
			continue;
		menu.addAction(QString::fromUtf8(obs_source_get_name(scene)), this, [sourceUuid, sceneUuid] {
			OBSSourceAutoRelease scene = sourceByUuid(sceneUuid);
			OBSSourceAutoRelease source = sourceByUuid(sourceUuid);
			if (!scene || !source)
				return;
			Kuro::get()->activateScene(scene, false);
			obs_sceneitem_t *item = obs_scene_find_source_recursive(obs_scene_from_source(scene),
										obs_source_get_name(source));
			if (item)
				obs_sceneitem_select(item, true);
		});
	}

	// Show/hide the source in each of those scenes (its eye in OBS's Sources).
	// Source names are unique in OBS, so the name finds its item in a scene.
	auto itemIn = [](const QString &sceneUuid, const QString &sourceUuid) -> obs_sceneitem_t * {
		OBSSourceAutoRelease scene = sourceByUuid(sceneUuid);
		OBSSourceAutoRelease source = sourceByUuid(sourceUuid);
		if (!scene || !source)
			return nullptr;
		return obs_scene_find_source_recursive(obs_scene_from_source(scene), obs_source_get_name(source));
	};
	menu.addSeparator();
	menu.addAction(T("Source.VisibleIn"))->setEnabled(false);
	for (const QString &sceneUuid : sceneUuids) {
		OBSSourceAutoRelease scene = sourceByUuid(sceneUuid);
		obs_sceneitem_t *item = itemIn(sceneUuid, sourceUuid);
		if (!scene || !item)
			continue;
		// The same eye as OBS's Sources list; clicking it flips it.
		const bool visible = obs_sceneitem_visible(item);
		QColor color = palette().color(QPalette::WindowText);
		if (!visible)
			color.setAlpha(120);
		menu.addAction(glyph(visible ? "eye" : "eye-off", color, 16),
			       QString::fromUtf8(obs_source_get_name(scene)), this, [itemIn, sceneUuid, sourceUuid] {
				       if (obs_sceneitem_t *item = itemIn(sceneUuid, sourceUuid))
					       obs_sceneitem_set_visible(item, !obs_sceneitem_visible(item));
			       });
	}
	menu.addAction(T("Source.HideAll"), this, [itemIn, sceneUuids, sourceUuid] {
		for (const QString &sceneUuid : sceneUuids) {
			if (obs_sceneitem_t *item = itemIn(sceneUuid, sourceUuid))
				obs_sceneitem_set_visible(item, false);
		}
	});
	menu.addSeparator();
	menu.addAction(T("Source.Properties"), this, [sourceUuid] {
		OBSSourceAutoRelease source = sourceByUuid(sourceUuid);
		if (source)
			obs_frontend_open_source_properties(source);
	});
	menu.addAction(T("Source.Filters"), this, [sourceUuid] {
		OBSSourceAutoRelease source = sourceByUuid(sourceUuid);
		if (source)
			obs_frontend_open_source_filters(source);
	});
	menu.exec(QCursor::pos());
}

// Moves a scene row into a group, or to the top level when group is null.
void SceneDock::moveScene(QTreeWidgetItem *item, QTreeWidgetItem *group)
{
	QTreeWidgetItem *parent = item->parent();
	if (parent)
		parent->removeChild(item);
	else
		tree->takeTopLevelItem(tree->indexOfTopLevelItem(item));
	if (group)
		group->addChild(item);
	else
		tree->addTopLevelItem(item);
	store();
}

void SceneDock::showMenu(const QPoint &pos)
{
	// A menu action can run after the tree was rebuilt (a scene was added
	// elsewhere while the menu was open), so actions look items up again by
	// UUID or name instead of keeping item pointers.
	QTreeWidgetItem *item = tree->itemAt(pos);
	if (item && item->data(0, SourceRole).isValid()) {
		if (isSource(item))
			showSourceMenu(item->data(0, SourceRole).toString(), item->data(0, ScenesRole).toStringList());
		return;
	}

	auto findScene = [this](const QString &uuid) -> QTreeWidgetItem * {
		for (QTreeWidgetItemIterator it(tree); *it; ++it) {
			if ((*it)->data(0, UuidRole).toString() == uuid)
				return *it;
		}
		return nullptr;
	};
	auto findGroup = [this](int index) -> QTreeWidgetItem * {
		QTreeWidgetItem *top = tree->topLevelItem(index);
		return top && isGroup(top) ? top : nullptr;
	};

	QMenu menu(this);
	if (item && isGroup(item)) {
		const int index = tree->indexOfTopLevelItem(item);
		menu.addAction(T("RenameGroup"), this, [this, findGroup, index] {
			QTreeWidgetItem *group = findGroup(index);
			if (!group)
				return;
			const QString name = askName(T("RenameGroup"), group->data(0, GroupRole).toString());
			if (name.isEmpty() || !(group = findGroup(index)))
				return;
			group->setData(0, GroupRole, name);
			store();
		});
		menu.addAction(T("DeleteGroup"), this, [this, findGroup, index] {
			QTreeWidgetItem *group = findGroup(index);
			if (!group)
				return;
			// The scenes stay in the dock, where the group was.
			const QList<QTreeWidgetItem *> children = group->takeChildren();
			delete tree->takeTopLevelItem(index);
			tree->insertTopLevelItems(index, children);
			store();
		});
		menu.addSeparator();
	} else if (item && isScene(item)) {
		const QString uuid = item->data(0, UuidRole).toString();
		const QTreeWidgetItem *currentGroup = item->parent();

		menu.addAction(T("RenameScene"), this, [this, uuid] { renameScene(uuid); });
		menu.addAction(T("DuplicateScene"), this, [this, uuid] { addScene(uuid); });
		menu.addAction(T("Source.Filters"), this, [uuid] {
			if (OBSSourceAutoRelease scene = sourceByUuid(uuid))
				obs_frontend_open_source_filters(scene);
		});
		menu.addSeparator();

		const bool favorite = item->data(0, StarRole).toInt() == 2;
		menu.addAction(glyph(favorite ? "star" : "star-filled", favorite ? KuroMuted : StarColor, 14),
			       T(favorite ? "Favorite.Remove" : "Favorite.Add"), this,
			       [uuid] { toggleInTab(1, uuid); });
		if (tab() >= 2) {
			const int t = tab();
			menu.addAction(T("Tab.RemoveFromThis"), this, [uuid, t] { toggleInTab(t, uuid); });
		}
		if (all) {
			QMenu *tabMenu = menu.addMenu(T("Tab.AddTo"));
			for (int t = 2; t < tabs->count(); t++) {
				QAction *action =
					tabMenu->addAction(tabs->tabText(t), this, [uuid, t] { toggleInTab(t, uuid); });
				action->setCheckable(true);
				action->setChecked(tabScenes(t).contains(uuid));
			}
			if (!tabMenu->isEmpty())
				tabMenu->addSeparator();
			tabMenu->addAction(T("Tab.New"), this, [this, uuid] {
				const QString name = askName(T("Tab.New"));
				if (!name.isEmpty())
					addSceneTab(name, uuid);
			});
		}
		menu.addSeparator();
		if (favoritesView()) { // a flat list: no groups or colors here
			if (!all)
				menu.addAction(T("Tab.Merge"), this,
					       [this] { Kuro::get()->setTabDetached(tabId, false); });
			menu.addAction(T("NewScene"), this, [this] { addScene(); });
			menu.addAction(T("Settings.Open"), this, [this] { showSettingsDialog(this); });
			menu.exec(tree->viewport()->mapToGlobal(pos));
			return;
		}

		QMenu *move = menu.addMenu(T("MoveToGroup"));
		for (int i = 0; i < tree->topLevelItemCount(); i++) {
			QTreeWidgetItem *group = tree->topLevelItem(i);
			if (!isGroup(group))
				continue;
			QAction *action = move->addAction(group->data(0, GroupRole).toString(), this,
							  [this, findScene, findGroup, uuid, i] {
								  QTreeWidgetItem *scene = findScene(uuid);
								  QTreeWidgetItem *group = findGroup(i);
								  if (scene && group)
									  moveScene(scene, group);
							  });
			action->setCheckable(true);
			action->setChecked(group == currentGroup);
		}
		if (!move->isEmpty())
			move->addSeparator();
		move->addAction(T("NewGroup"), this, [this, findScene, uuid] {
			const QString name = askName(T("NewGroup"));
			QTreeWidgetItem *scene = findScene(uuid);
			if (name.isEmpty() || !scene)
				return;
			moveScene(scene, makeGroup(name, false, 0));
		});
		if (currentGroup) {
			menu.addAction(T("RemoveFromGroup"), this, [this, findScene, uuid] {
				if (QTreeWidgetItem *scene = findScene(uuid))
					moveScene(scene, nullptr);
			});
		}

		// Scene colors are shared by every dock.
		QMenu *colorMenu = menu.addMenu(T("Color"));
		auto setColor = [](const QString &uuid, const QString &hex) {
			Kuro *kuro = Kuro::get();
			QJsonObject colors = kuro->col["colors"].toObject();
			if (hex.isEmpty())
				colors.remove(uuid);
			else
				colors[uuid] = hex;
			kuro->col["colors"] = colors;
			// Picking a color means the user wants to see it: turn the
			// "show scene colors" setting back on if it was off.
			if (!hex.isEmpty() && !kuro->opt("showColors")) {
				kuro->cfg["showColors"] = true;
				kuro->settingsEdited();
			}
			kuro->saveCol();
		};
		for (const auto &entry : SceneColors) {
			QPixmap swatch(14, 14);
			swatch.fill(QColor(entry.hex));
			const QString hex = QString::fromUtf8(entry.hex);
			colorMenu->addAction(QIcon(swatch), T(entry.key), this,
					     [setColor, uuid, hex] { setColor(uuid, hex); });
		}
		colorMenu->addSeparator();
		colorMenu->addAction(T("Color.None"), this, [setColor, uuid] { setColor(uuid, QString()); });

		// Deleting the scene itself (not just from a tab) is offered in All only.
		if (all && tab() == 0) {
			menu.addSeparator();
			QAction *remove = menu.addAction(T("DeleteScene"), this, [this, uuid] {
				OBSSourceAutoRelease scene = sourceByUuid(uuid);
				if (!scene)
					return;
				const QString name = QString::fromUtf8(obs_source_get_name(scene));
				QMessageBox box(QMessageBox::Warning, T("DeleteScene.Title"),
						T("DeleteScene.Confirm").arg(name),
						QMessageBox::Yes | QMessageBox::Cancel, this);
				box.setDefaultButton(QMessageBox::Cancel); // Enter must not delete
				box.button(QMessageBox::Yes)->setText(T("DeleteScene.Yes"));
				if (box.exec() == QMessageBox::Yes)
					obs_source_remove(scene); // OBS updates its scene list and every dock
			});
			// OBS needs at least one scene.
			obs_frontend_source_list scenes = {};
			obs_frontend_get_scenes(&scenes);
			remove->setEnabled(scenes.sources.num > 1);
			obs_frontend_source_list_free(&scenes);
		}
		menu.addSeparator();
	}

	menu.addAction(T("NewScene"), this, [this] { addScene(); });
	if (!favoritesView()) {
		menu.addAction(T("NewGroup"), this, [this] {
			const QString name = askName(T("NewGroup"));
			if (name.isEmpty())
				return;
			makeGroup(name, false, 0);
			store();
		});
	}
	menu.addSeparator();
	if (!all)
		menu.addAction(T("Tab.Merge"), this, [this] { Kuro::get()->setTabDetached(tabId, false); });
	menu.addAction(T("Settings.Open"), this, [this] { showSettingsDialog(this); });
	menu.exec(tree->viewport()->mapToGlobal(pos));
}

QString SceneDock::askName(const QString &title, const QString &initial, const QString &label)
{
	bool ok = false;
	const QString name = QInputDialog::getText(this, title, label.isEmpty() ? T("GroupName") : label,
						   QLineEdit::Normal, initial, &ok)
				     .trimmed();
	return ok ? name : QString();
}

// Source names are unique in OBS. Warns and returns true if the name is in use.
bool SceneDock::nameTaken(const QString &name, const QString &title)
{
	OBSSourceAutoRelease taken = obs_get_source_by_name(name.toUtf8().constData());
	if (taken)
		QMessageBox::warning(this, title, T("NewScene.Taken").arg(name));
	return taken != nullptr;
}

// Creates an OBS scene, or a copy of the scene copyOf (by UUID). Made from
// Favorites or a user tab, it lands there too. The program scene stays as it
// is: this may run mid-stream.
void SceneDock::addScene(const QString &copyOf)
{
	OBSSourceAutoRelease original;
	if (!copyOf.isEmpty() && !(original = sourceByUuid(copyOf)))
		return;
	const QString base = original ? QString::fromUtf8(obs_source_get_name(original)) : QString();
	QString name;
	for (int n = original ? 2 : 1;; n++) {
		name = original ? QStringLiteral("%1 %2").arg(base).arg(n) : T("NewScene.Default").arg(n);
		OBSSourceAutoRelease taken = obs_get_source_by_name(name.toUtf8().constData());
		if (!taken)
			break;
	}
	const QString title = T(original ? "DuplicateScene.Title" : "NewScene.Title");
	name = askName(title, name, T("NewScene.Name"));
	if (name.isEmpty() || nameTaken(name, title))
		return;
	const int target = tab(); // before OBS adds the scene and the dock rebuilds
	OBSSceneAutoRelease scene =
		original ? obs_scene_duplicate(obs_scene_from_source(original), name.toUtf8().constData(),
					       OBS_SCENE_DUP_REFS)
			 : obs_scene_create(name.toUtf8().constData());
	if (scene && target >= 1)
		toggleInTab(target, uuidOf(obs_scene_get_source(scene)));
}

// OBS sends source_rename, and every dock follows it.
void SceneDock::renameScene(const QString &uuid)
{
	OBSSourceAutoRelease scene = sourceByUuid(uuid);
	if (!scene)
		return;
	const QString old = QString::fromUtf8(obs_source_get_name(scene));
	const QString name = askName(T("RenameScene.Title"), old, T("NewScene.Name"));
	if (name.isEmpty() || name == old || nameTaken(name, T("RenameScene.Title")))
		return;
	obs_source_set_name(scene, name.toUtf8().constData());
}

} // namespace

QWidget *makeSceneDock(const QString &dockId, bool allScenes, QWidget *parent)
{
	return new SceneDock(dockId, allScenes, parent);
}
