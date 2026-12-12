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

#include <QHBoxLayout>
#include <QInputDialog>
#include <QLineEdit>
#include <QMessageBox>
#include <QMenu>
#include <QPainter>
#include <QPlainTextEdit>
#include <QStyle>
#include <QTabBar>
#include <QTabWidget>
#include <QToolButton>
#include <QVBoxLayout>

namespace {

// ---------------------------------------------------------------- bar

// Icon buttons. The emergency button turns solid red while active, in either
// theme, because it has to be unmistakable mid-stream.
class BarDock : public QWidget {
public:
	explicit BarDock(QWidget *parent) : QWidget(parent)
	{
		Kuro *kuro = Kuro::get();

		emergency = new QToolButton(this);
		emergency->setObjectName("emergency");
		emergency->setCheckable(true);
		emergency->setStyleSheet(
			"QToolButton:checked { background: #c62f2f; border: none; border-radius: 5px; }");
		refresh = new QToolButton(this);
		refresh->setToolTip(T("Bar.Refresh"));
		back = new QToolButton(this);
		for (QToolButton *button : {emergency, refresh, back}) {
			button->setFixedSize(44, 36);
			button->setIconSize(QSize(22, 22));
		}

		auto *layout = new QHBoxLayout(this);
		layout->setContentsMargins(6, 4, 6, 4);
		layout->setSpacing(6);
		layout->addWidget(emergency);
		layout->addWidget(refresh);
		layout->addWidget(back);

		layout->addSpacing(10);

		// Layout slots: click restores, right-click saves or clears.
		for (int slot = 1; slot <= Kuro::LayoutSlots; slot++) {
			auto *button = new QToolButton(this);
			button->setObjectName("barBtn");
			button->setText(QString::number(slot));
			button->setFixedSize(36, 36);
			button->setContextMenuPolicy(Qt::CustomContextMenu);
			QFont font; // only the weight is set, so the family still follows the dock (Inter)
			font.setBold(true);
			button->setFont(font);
			connect(button, &QToolButton::clicked, kuro, [slot] { Kuro::get()->restoreLayout(slot); });
			connect(button, &QToolButton::customContextMenuRequested, this, [this, slot] {
				QMenu menu(this);
				menu.addAction(T("Layout.Save").arg(slot), this,
					       [slot] { Kuro::get()->saveLayout(slot); });
				menu.addAction(T("Layout.Clear"), this, [slot] {
					    Kuro::get()->clearLayout(slot);
				    })->setEnabled(Kuro::get()->hasLayout(slot));
				menu.exec(QCursor::pos());
			});
			layout->addWidget(button);
			layoutButtons.append(button);
		}
		layout->addStretch();

		// Right-click on the bar itself (not on a slot button) opens settings.
		setContextMenuPolicy(Qt::CustomContextMenu);
		connect(this, &QWidget::customContextMenuRequested, this, [this] {
			QMenu menu(this);
			menu.addAction(T("Settings.Open"), this, [this] { showSettingsDialog(this); });
			menu.exec(QCursor::pos());
		});
		connect(emergency, &QToolButton::clicked, kuro, &Kuro::toggleEmergency);
		connect(refresh, &QToolButton::clicked, kuro, &Kuro::refreshBrowsers);
		connect(back, &QToolButton::clicked, kuro, &Kuro::goBack);
		connect(kuro, &Kuro::marksChanged, this, &BarDock::update); // program scene changed
		connect(kuro, &Kuro::emergencyChanged, this, &BarDock::update);
		connect(kuro, &Kuro::settingsChanged, this, &BarDock::update);
		connect(kuro, &Kuro::layoutsChanged, this, &BarDock::update);
		connect(kuro, &Kuro::scenesChanged, this, &BarDock::update); // theme icons arrive after load
		update();
	}

private:
	void update()
	{
		Kuro *kuro = Kuro::get();
		kuro->style(this);
		const bool on = kuro->emergencyOn();
		const QColor text = kuro->kuroTheme() ? QColor(0xe6, 0xe8, 0xec)
						      : palette().color(QPalette::ButtonText);
		emergency->setChecked(on);
		emergency->setIcon(glyph("stop", on ? QColor(Qt::white) : QColor(0xe0, 0x56, 0x4f), 20));
		emergency->setToolTip(on ? T("Bar.EmergencyOn") : T("Bar.Emergency"));
		emergency->setEnabled(on || kuro->cfg["emergency"].toObject()["enabled"].toBool(true));
		refresh->setIcon(glyph("sync", text, 22));
		back->setIcon(glyph("back", text, 22));
		const QString previous = kuro->previousSceneName();
		back->setEnabled(!previous.isEmpty());
		back->setToolTip(previous.isEmpty() ? T("Bar.BackNone") : T("Bar.Back").arg(previous));
		for (int i = 0; i < layoutButtons.size(); i++) {
			const bool saved = kuro->hasLayout(i + 1);
			layoutButtons[i]->setEnabled(true);
			layoutButtons[i]->setToolTip(saved ? T("Layout.Restore").arg(i + 1)
							   : T("Layout.Empty").arg(i + 1));
			QPalette palette = layoutButtons[i]->palette();
			palette.setColor(QPalette::ButtonText,
					 saved ? text : QColor(text.red(), text.green(), text.blue(), 110));
			layoutButtons[i]->setPalette(palette);
			// The Kuro stylesheet sets the text color, so the palette above
			// only counts in the OBS theme; the stylesheet dims via this property.
			if (layoutButtons[i]->property("empty").toBool() != !saved) {
				layoutButtons[i]->setProperty("empty", !saved);
				layoutButtons[i]->style()->unpolish(layoutButtons[i]);
				layoutButtons[i]->style()->polish(layoutButtons[i]);
			}
		}
	}

	QToolButton *emergency;
	QToolButton *refresh;
	QToolButton *back;
	QList<QToolButton *> layoutButtons;
};

// ---------------------------------------------------------------- notes

// Several named notes as tabs. Global, not per scene collection.
class NotesDock : public QWidget {
public:
	explicit NotesDock(QWidget *parent) : QWidget(parent), tabs(new QTabWidget(this))
	{
		Kuro *kuro = Kuro::get();
		kuro->style(this);

		tabs->setMovable(true);
		tabs->tabBar()->setContextMenuPolicy(Qt::CustomContextMenu);
		// Tabs keep the OBS theme's own look, like the tabs of stacked docks.
		// Same tab sizing as the Kuro Scenes dock: snug tabs, not min-width 50px.
		tabs->tabBar()->setStyleSheet(
			"QTabBar::tab { min-width: 0; padding-left: 14px; padding-right: 14px; }");
		// "+" is a real (theme-styled) square button, as tall as a tab.
		auto *add = new QToolButton(this);
		add->setObjectName("tabAdd");
		add->setIcon(glyph("plus",
				   kuro->kuroTheme() ? QColor(0x8a, 0x90, 0xa0) : palette().color(QPalette::ButtonText),
				   14));
		add->setToolTip(T("Notes.New"));

		auto *layout = new QVBoxLayout(this);
		layout->setContentsMargins(6, 6, 6, 6);
		layout->addWidget(tabs);

		for (const QJsonValue value : kuro->cfg["notes"].toArray()) {
			const QJsonObject note = value.toObject();
			addTab(note["name"].toString(), note["text"].toString());
		}
		if (tabs->count() == 0)
			addTab(T("Notes.Default"), QString());
		const int side = tabs->tabBar()->sizeHint().height() - 4;
		add->setFixedSize(side, side);
		// Not a corner widget (that sits at the far right): it floats right
		// after the last tab and follows it on every tab bar resize.
		add->setParent(tabs);
		tabs->tabBar()->installEventFilter(this);
		this->add = add;

		connect(add, &QToolButton::clicked, this, [this] {
			addTab(T("Notes.Untitled").arg(tabs->count() + 1), QString());
			tabs->setCurrentIndex(tabs->count() - 1);
			store();
		});
		connect(tabs->tabBar(), &QTabBar::tabMoved, this, [this] {
			store();
			placeAdd();
		});
		// Right-click and double-click both open the tab's menu.
		connect(tabs->tabBar(), &QTabBar::customContextMenuRequested, this,
			[this](const QPoint &pos) { showTabMenu(tabs->tabBar()->tabAt(pos)); });
		connect(tabs->tabBar(), &QTabBar::tabBarDoubleClicked, this, [this](int index) { showTabMenu(index); });
		connect(kuro, &Kuro::settingsChanged, this, [this] { Kuro::get()->style(this); });
	}

protected:
	bool eventFilter(QObject *watched, QEvent *event) override
	{
		if (watched == tabs->tabBar() &&
		    (event->type() == QEvent::Resize || event->type() == QEvent::Move || event->type() == QEvent::Show))
			placeAdd();
		return QWidget::eventFilter(watched, event);
	}

private:
	void placeAdd()
	{
		QTabBar *bar = tabs->tabBar();
		if (!add || bar->count() == 0)
			return;
		const QRect last = bar->tabRect(bar->count() - 1);
		const QPoint at = bar->mapTo(tabs, last.topRight());
		const int x = std::min(at.x() + 4, tabs->width() - add->width());
		add->move(x, at.y() + (last.height() - add->height()) / 2);
		add->raise();
		add->show();
	}

	void showTabMenu(int index)
	{
		if (index < 0)
			return;
		QWidget *page = tabs->widget(index); // stays valid if tabs are moved meanwhile
		QMenu menu(this);
		menu.addAction(T("Notes.Rename"), this, [this, page] {
			bool ok = false;
			const QString name = QInputDialog::getText(this, T("Notes.Rename"), T("Notes.Name"),
								   QLineEdit::Normal,
								   tabs->tabText(tabs->indexOf(page)), &ok)
						     .trimmed();
			const int at = tabs->indexOf(page);
			if (ok && !name.isEmpty() && at >= 0) {
				tabs->setTabText(at, name);
				store();
			}
		});
		QAction *remove = menu.addAction(T("Notes.Delete"), this, [this, page] {
			const int at = tabs->indexOf(page);
			auto *editor = qobject_cast<QPlainTextEdit *>(page);
			// Deleting throws text away; only ask when there is some.
			if (at < 0 || (editor && !editor->toPlainText().trimmed().isEmpty() &&
				       QMessageBox::question(this, T("Notes.Delete"),
							     T("Notes.DeleteConfirm").arg(tabs->tabText(at))) !=
					       QMessageBox::Yes))
				return;
			delete page;
			store();
		});
		remove->setEnabled(tabs->count() > 1); // keep one note to write in
		menu.exec(QCursor::pos());
	}

	void addTab(const QString &name, const QString &text)
	{
		auto *editor = new QPlainTextEdit(text, tabs);
		connect(editor, &QPlainTextEdit::textChanged, this, [this] { store(true); });
		tabs->addTab(editor, name);
	}

	void store(bool typing = false)
	{
		QJsonArray notes;
		for (int i = 0; i < tabs->count(); i++) {
			auto *editor = qobject_cast<QPlainTextEdit *>(tabs->widget(i));
			notes.append(QJsonObject{{"name", tabs->tabText(i)},
						 {"text", editor ? editor->toPlainText() : QString()}});
		}
		Kuro *kuro = Kuro::get();
		kuro->cfg["notes"] = notes;
		if (typing)
			kuro->saveCfgSoon();
		else
			kuro->saveCfg();
	}

	QTabWidget *tabs;
	QToolButton *add = nullptr;
};

} // namespace

QWidget *makeBarDock(QWidget *parent)
{
	return new BarDock(parent);
}

QWidget *makeNotesDock(QWidget *parent)
{
	return new NotesDock(parent);
}
