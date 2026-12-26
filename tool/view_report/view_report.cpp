// Viewer for the JSON of build_report.py
//
//   build_report.py --shard --json report.json
//   g++ -std=c++17 -O2 -fPIC view_report.cpp -o view_report $(pkg-config --cflags --libs Qt5Widgets)
//   ./view_report [report.json]     asks for the file without argument
//
// One tab for each list of the report, the selected row is shown in full below. The search looks in
// everything, the full lists included. Ctrl+O opens, F5 reloads, Ctrl+F searches. Times are GMT.

#include <QtWidgets>

enum { SortRole = Qt::UserRole, SearchRole, ObjectRole };

// the columns of each tab, the keys that are not here are only in the details, or are tabs of their own in the report
static const QHash<QString, QStringList> Keys = {
	{"report", {"checks", "processes", "messages", "steps", "services", "shard_messages", "disk"}},
	{"checks", {"level", "area", "text", "items"}},
	{"processes", {"step", "process", "longest", "last", "last_run", "fail", "error", "warn", "projects"}},
	{"messages", {"level", "where", "count", "message", "projects"}},
	{"steps", {"step", "end", "time", "lines", "fail", "error", "warn", "copied", "skipped", "projects", "latest"}},
	{"services", {"name", "id", "state", "alive", "start", "last", "lines", "fail", "error", "warn"}},
	{"shard_messages", {"level", "where", "count", "message"}},
	{"disk", {"directory", "files", "bytes", "newest"}},
	{"projects", {"project", "time", "fail", "error", "warn"}},
};
static const QStringList Levels = {"fail", "error", "warn", "info", "ok"};
static const QStringList Colors = {"#d64541", "#d64541", "#d08700", "#3a86c8", "#38944a"};
static const QStringList Wide = {"text", "message", "process", "step", "name", "directory"}; // the column that fills the table

// the tooltips of the header, the tabs and the columns, of a key everywhere or in one tab
static const QHash<QString, QString> Help = {
	{"FAIL", "Checks that failed: data is missing or wrong"},
	{"WARN", "Checks to look at: data that is old, not rebuilt or named in another case"},
	{"INFO", "Checks that are only informative"},
	{"OK", "Checks that passed"},
	{"generated", "When the report was made"},
	{"runs", "Runs of the pipeline scripts found in the snapshots"},
	{"files", "Log files in the logs directory"},
	{"lines", "Lines in the logs"},
	{"bytes", "Size of the files"},
	{"checks", "Is the data complete and up to date?"},
	{"processes", "Time and errors of each process of the pipeline"},
	{"messages", "Messages of the build, the similar ones grouped"},
	{"steps", "Every run of the pipeline scripts"},
	{"services", "Services of shard_dev, since their last start"},
	{"shard_messages", "Messages of the services, the similar ones grouped"},
	{"disk", "Files of the pipeline directories"},
	{"level", "How serious it is"},
	{"area", "Step or process that the check is about"},
	{"text", "Result of the check"},
	{"items", "Number of files or names concerned, listed in the details"},
	{"step", "Script of the pipeline: setup, export, build, install..."},
	{"process", "Part of a step, a folder of build_gamedata/processes"},
	{"longest", "Longest time over all the runs"},
	{"last", "Time in the latest run"},
	{"last_run", "End of the latest run that included this process"},
	{"fail", "Log lines where a tool gave up or was not found: assert, abort, FAIL"},
	{"error", "Log lines with an error or an exception"},
	{"warn", "Log lines with a warning, many are harmless"},
	{"projects", "Parts of the game data that use this process: a continent, an ecosystem..."},
	{"steps/projects", "Parts of the game data in this run: 48 is a full build, 0 a step that only copies"},
	{"messages/projects", "Parts of the game data that logged this message"},
	{"where", "Process that logged the message"},
	{"shard_messages/where", "Service that logged the message"},
	{"count", "Number of times it was logged"},
	{"message", "The message, with * for the names, N for the numbers and ZONE for the zones"},
	{"end", "End of the run"},
	{"time", "Duration of the run"},
	{"copied", "Files copied or built, logged as source -> destination"},
	{"skipped", "Files that were already up to date"},
	{"latest", "Is it the latest run of this step?"},
	{"name", "Folder of the service in shard_dev"},
	{"id", "Short name of the service in NeL"},
	{"state", "State that the service wrote in its folder"},
	{"alive", "Is its process seen from where the report was made? Always no from another container"},
	{"start", "Last start of the service"},
	{"services/last", "Last time it wrote in its log"},
	{"services/lines", "Log lines since its last start"},
	{"directory", "Directory of the pipeline"},
	{"disk/files", "Number of files"},
	{"newest", "Date of the newest file"},
};

// the colors come from the palette, to follow the light or dark theme of the desktop
static const char *Style = R"(
	QLineEdit { padding: 4px 6px; border: 1px solid palette(mid); background: palette(base); }
	QLineEdit:focus { border-color: palette(highlight); }
	QTabWidget::pane { border: none; }
	QTabWidget::tab-bar { left: 0; }
	QTabBar::tab { padding: 5px 12px; border: none; border-bottom: 2px solid transparent; }
	QTabBar::tab:selected { border-bottom-color: palette(highlight); }
	QTabBar::tab:hover:!selected { border-bottom-color: palette(mid); }
	QTableView, QTextBrowser { border: 1px solid palette(mid); background: palette(base); }
	QTableView::item { padding: 0 14px 0 6px; border: none; }
	QHeaderView { background: transparent; }
	QHeaderView::section { padding: 4px 17px 4px 6px; border: none; border-right: 1px solid rgba(128, 128, 128, 170); border-bottom: 1px solid rgba(128, 128, 128, 170); background: palette(button); font-weight: bold; }
	QHeaderView::section:last { border-right: none; }
	QHeaderView::up-arrow, QHeaderView::down-arrow { subcontrol-origin: padding; subcontrol-position: center right; width: 9px; height: 9px; right: 4px; }
	QSplitter::handle { background: transparent; }
	QPushButton { padding: 4px 10px; border: 1px solid rgba(128, 128, 128, 70); background: transparent; }
	QPushButton:hover, QPushButton:focus { border-color: rgba(128, 128, 128, 150); }
	QPushButton:hover { background: rgba(128, 128, 128, 35); }
	QPushButton:pressed { background: rgba(128, 128, 128, 70); }
)";

static QString helpOf(const QString &tab, const QString &key)
{
	return Help.value(tab + "/" + key, Help.value(key));
}

static QStringList keysOf(const QString &name, const QJsonObject &object)
{
	QStringList keys = Keys.value(name);
	for (const QString &key : object.keys())
		if (!keys.contains(key))
			keys << key;
	return keys;
}

// last_run is shown as Last run
static QString toLabel(QString key)
{
	key.replace('_', ' ');
	return key.left(1).toUpper() + key.mid(1);
}

static QString toText(const QString &key, const QJsonValue &value)
{
	const QLocale locale(QLocale::English);
	if (value.isArray())
		return locale.toString(value.toArray().size());
	if (value.isBool())
		return value.toBool() ? "yes" : "no";
	if (value.isDouble() && key == "bytes")
		return locale.formattedDataSize(qint64(value.toDouble()), 1, QLocale::DataSizeSIFormat);
	if (value.isDouble() && QStringList{"time", "longest", "last"}.contains(key))
	{
		// only the projects built together have their time to the second, the others have whole minutes
		const int seconds = qRound(value.toDouble() * 60), minutes = seconds / 60;
		if (minutes < 60 && seconds % 60)
			return (minutes ? QString("%1m ").arg(minutes) : QString()) + QString("%1s").arg(seconds % 60);
		return minutes >= 60 ? QString("%1h%2").arg(minutes / 60).arg(minutes % 60, 2, 10, QChar('0')) : minutes ? QString("%1m").arg(minutes) : "<1m";
	}
	if (value.isDouble())
		return locale.toString(qint64(value.toDouble()));
	static const QRegularExpression date("^(\\d{4}-\\d\\d-\\d\\d)T(\\d\\d:\\d\\d).*$");
	return value.toString().replace(date, "\\1 \\2");
}

// The color of a level, or of a number of failures, errors or warnings
static QString colorOf(const QString &key, const QJsonValue &value)
{
	return Colors.value(Levels.indexOf(key == "level" ? value.toString().toLower() : value.toDouble() > 0 ? key.toLower() : QString()));
}

// A folder to open, or a shape for each level, not only a color: a cross, a triangle, a disc or a check
// mark. Drawn, as the symbols of the fonts are not aligned with the text
static QPixmap toIcon(const QString &name, const QColor &color, int size, qreal ratio)
{
	QPixmap pixmap(QSize(size, size) * ratio);
	pixmap.fill(Qt::transparent);
	QPainter painter(&pixmap);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.scale(pixmap.width() / 10., pixmap.height() / 10.);
	painter.setPen(QPen(color, name == "open" ? 0.8 : 2.2, Qt::SolidLine, Qt::SquareCap, name == "open" ? Qt::RoundJoin : Qt::BevelJoin));
	if (name == "open")
	{
		painter.drawPolyline(QPolygonF({{0.6, 8.8}, {0.6, 1.4}, {3.6, 1.4}, {4.6, 2.6}, {8, 2.6}, {8, 4.2}}));
		painter.drawPolygon(QPolygonF({{0.6, 8.8}, {2.4, 4.2}, {9.5, 4.2}, {7.9, 8.8}}));
	}
	else if (name == "ok")
		painter.drawPolyline(QPolygonF({{0.8, 5.8}, {3.8, 8.8}, {9.2, 2}}));
	else if (name == "fail" || name == "error")
		painter.drawLines(QVector<QLineF>{{1, 1, 9, 9}, {9, 1, 1, 9}});
	else
	{
		painter.setPen(Qt::NoPen);
		painter.setBrush(color);
		name == "warn" ? painter.drawPolygon(QPolygonF({{5, 0}, {10, 10}, {0, 10}})) : painter.drawEllipse(QRectF(0, 0, 10, 10));
	}
	painter.end();
	pixmap.setDevicePixelRatio(ratio);
	return pixmap;
}

// The icon of the application: a page of a log, a line for each level. view_report.ico holds the same sizes
static QIcon appIcon()
{
	QIcon icon;
	for (int size : {16, 20, 24, 32, 40, 48, 64, 128, 256})
	{
		QPixmap pixmap(size, size);
		pixmap.fill(Qt::transparent);
		QPainter painter(&pixmap);
		painter.setRenderHint(QPainter::Antialiasing);
		painter.scale(size / 16., size / 16.);
		QLinearGradient paper(0, 0, 0, 16);
		paper.setColorAt(0, "#ffffff");
		paper.setColorAt(1, "#d5deea");
		painter.setPen(QPen(QColor("#3c506a"), 1, Qt::SolidLine, Qt::SquareCap, Qt::RoundJoin));
		painter.setBrush(paper);
		painter.drawPolygon(QPolygonF({{1.5, 0.5}, {10.5, 0.5}, {14.5, 4.5}, {14.5, 15.5}, {1.5, 15.5}}));
		painter.setBrush(QColor("#9db0c8"));
		painter.drawPolygon(QPolygonF({{10.5, 0.5}, {14.5, 4.5}, {10.5, 4.5}}));
		painter.setPen(Qt::NoPen);
		for (int line = 0; line < 3; ++line)
		{
			painter.setBrush(QColor(Colors[line * 2])); // fail, warn and ok
			painter.drawRect(QRectF(3, 6 + line * 3, 2, 2));
			painter.setBrush(QColor("#7488a2"));
			painter.drawRect(QRectF(6, 6 + line * 3, line == 1 ? 5 : 7, 2));
		}
		painter.end();
		icon.addPixmap(pixmap);
	}
	return icon;
}

static QString toHtml(const QString &key, const QJsonValue &value)
{
	QString html;
	if (value.isObject())
	{
		for (const QString &name : keysOf(key, value.toObject()))
			if (value.toObject().contains(name))
				html += QString("<tr><td style='padding: 1px 16px 1px 0'><b>%1</b></td><td style='padding: 1px 0'>%2</td></tr>").arg(toLabel(name), toHtml(name, value[name]));
		return "<table>" + html + "</table>";
	}
	if (!value.isArray())
		return QString("<span style='color:%1'>%2</span>").arg(colorOf(key, value), toText(key, value).toHtmlEscaped());
	const QJsonArray array = value.toArray();
	if (!array.first().isObject())
	{
		for (const QJsonValue &item : array)
			html += (html.isEmpty() ? "" : "<br>") + toText(key, item).toHtmlEscaped();
		return html;
	}
	const QStringList columns = keysOf(key, array.first().toObject());
	QString header;
	for (const QString &column : columns)
		header += "<th align='left' style='padding: 0 16px 2px 0'>" + toLabel(column) + "</th>";
	for (const QJsonValue &item : array)
	{
		html += "<tr>";
		for (const QString &column : columns)
			html += "<td style='padding: 0 16px 0 0'>" + toHtml(column, item[column]) + "</td>";
		html += "</tr>";
	}
	return "<table><tr>" + header + "</tr>" + html + "</table>";
}

// All the values, to search in them
static QString toSearch(const QJsonValue &value)
{
	QString text = value.isObject() || value.isArray() ? QString() : value.toVariant().toString() + '\n';
	for (const QJsonValue &item : value.toArray())
		text += toSearch(item);
	for (const QJsonValue &item : value.toObject())
		text += toSearch(item);
	return text;
}

// Its icon has the color of the text, light or dark
struct OpenButton : QPushButton
{
	OpenButton() : QPushButton(" Open...") { draw(); }
	void draw() { setIcon(toIcon("open", qApp->palette().color(QPalette::WindowText), 16, qApp->devicePixelRatio())); }

	void changeEvent(QEvent *event) override
	{
		QPushButton::changeEvent(event);
		if (event->type() == QEvent::PaletteChange)
			draw();
	}
};

// All the columns can be resized, the wide one takes what the window gains or loses
struct Table : QTableView
{
	int wide = 0, wanted = 0; // the width that the wide column would have without a minimum

	void resizeEvent(QResizeEvent *event) override
	{
		QTableView::resizeEvent(event);
		const int before = wanted ? event->oldSize().width() : horizontalHeader()->length();
		if (columnWidth(wide) != qMax(100, wanted)) // not filled yet, or resized by the user
			wanted = columnWidth(wide);
		wanted += event->size().width() - before;
		setColumnWidth(wide, qMax(100, wanted));
	}
};

static QWidget *createTab(const QString &name, const QJsonArray &rows, const QLineEdit *search)
{
	const QStringList columns = Keys.value(name, rows.first().toObject().keys());
	auto *splitter = new QSplitter(Qt::Vertical);
	auto *view = new Table;
	auto *details = new QTextBrowser;
	auto *model = new QStandardItemModel(rows.size(), columns.size(), splitter);
	auto *proxy = new QSortFilterProxyModel(splitter);
	splitter->addWidget(view);
	splitter->addWidget(details);
	splitter->setSizes({500, 300});
	splitter->setHandleWidth(6);
	details->document()->setDocumentMargin(8);

	for (int column = 0; column < columns.size(); ++column)
	{
		const QJsonValue value = rows.first()[columns[column]];
		auto *item = new QStandardItem(toLabel(columns[column]));
		item->setTextAlignment((value.isDouble() || value.isArray() ? Qt::AlignRight : Qt::AlignLeft) | Qt::AlignVCenter);
		item->setToolTip(helpOf(name, columns[column]));
		model->setHorizontalHeaderItem(column, item);
	}
	for (int row = 0; row < rows.size(); ++row)
	{
		const QJsonObject object = rows[row].toObject();
		for (int column = 0; column < columns.size(); ++column)
		{
			const QString &key = columns[column];
			const QJsonValue value = object[key];
			auto *item = new QStandardItem(toText(key, value));
			item->setData(key == "level" ? Levels.indexOf(value.toString().toLower()) : value.isArray() ? value.toArray().size() : value.toVariant(), SortRole);
			if (value.isDouble() || value.isArray())
				item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
			if (const QString color = colorOf(key, value); !color.isEmpty())
				item->setForeground(QColor(color));
			model->setItem(row, column, item);
		}
		model->item(row)->setData(toSearch(object), SearchRole);
		model->item(row)->setData(object, ObjectRole);
	}
	proxy->setSourceModel(model);
	proxy->setSortRole(SortRole);
	proxy->setFilterRole(SearchRole);
	proxy->setFilterCaseSensitivity(Qt::CaseInsensitive);

	view->setModel(proxy);
	view->setSelectionBehavior(QAbstractItemView::SelectRows);
	view->setSelectionMode(QAbstractItemView::SingleSelection);
	view->setEditTriggers(QAbstractItemView::NoEditTriggers);
	view->setAlternatingRowColors(true);
	view->setShowGrid(false);
	view->verticalHeader()->hide();
	view->verticalHeader()->setDefaultSectionSize(view->fontMetrics().height() + 8);
	view->horizontalHeader()->setHighlightSections(false);
	view->horizontalHeader()->setSortIndicator(columns.first() == "level" ? 0 : -1, Qt::AscendingOrder); // the worst first, or as in the report
	view->setSortingEnabled(true);
	view->resizeColumnsToContents();
	for (int column = 0; column < columns.size(); ++column)
		if (Wide.contains(columns[column]))
			view->wide = column;
	QObject::connect(view->selectionModel(), &QItemSelectionModel::currentRowChanged, details, [=](const QModelIndex &current) {
		details->setHtml(current.isValid() ? toHtml(name, current.sibling(current.row(), 0).data(ObjectRole).toJsonObject()) : QString());
		if (!search->text().isEmpty())
			details->find(search->text());
	});
	QObject::connect(search, &QLineEdit::textChanged, splitter, [=](const QString &text) {
		proxy->setFilterFixedString(text);
		view->setCurrentIndex(QModelIndex());
		view->selectRow(0);
	});
	proxy->setFilterFixedString(search->text());
	view->selectRow(0);
	return splitter;
}

int main(int argc, char **argv)
{
	QApplication app(argc, argv);
	app.setWindowIcon(appIcon());
	QMainWindow window;
	auto *header = new QHBoxLayout;
	auto *button = new OpenButton;
	auto *name = new QLabel;
	auto *levels = new QWidget;
	auto *footer = new QHBoxLayout;
	auto *counts = new QHBoxLayout(levels);
	auto *folders = new QLabel;
	auto *search = new QLineEdit;
	auto *tabs = new QTabWidget;
	auto *central = new QWidget;
	auto *layout = new QVBoxLayout(central);
	layout->setContentsMargins(8, 8, 8, 8);
	layout->setSpacing(6);
	layout->addLayout(header);
	layout->addWidget(search);
	layout->addWidget(tabs, 1);
	layout->addLayout(footer);
	footer->addWidget(folders, 1);
	footer->addWidget(levels);
	folders->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred); // long paths do not widen the window
	folders->setTextInteractionFlags(Qt::TextSelectableByMouse);
	app.setStyleSheet(Style);
	tabs->setDocumentMode(true);
	tabs->tabBar()->setDrawBase(false);
	button->setToolTip("Open another report (Ctrl+O)");
	header->setSpacing(18);
	header->addWidget(button);
	header->addWidget(name);
	counts->setContentsMargins(0, 0, 0, 0);
	counts->setSpacing(6);
	QHash<QString, QLabel *> labels;
	for (const QString &key : QStringList{"FAIL", "WARN", "INFO", "OK", "generated", "runs", "files", "lines", "bytes"})
	{
		labels[key] = new QLabel;
		labels[key]->setToolTip(helpOf("report", key));
		const int level = Levels.indexOf(key.toLower());
		if (level >= 0)
		{
			auto *icon = new QLabel;
			icon->setPixmap(toIcon(Levels[level], QColor(Colors[level]), (icon->fontMetrics().capHeight() - 2) | 1, app.devicePixelRatio()));
			icon->setContentsMargins(0, 0, 0, 2); // the digits are a bit above the middle of the line
			icon->setToolTip(labels[key]->toolTip());
			counts->addSpacing(12);
			counts->addWidget(icon);
		}
		(level < 0 ? header : counts)->addWidget(labels[key]);
	}
	header->addStretch();
	search->setPlaceholderText("Search in everything (Ctrl+F)");
	search->setClearButtonEnabled(true);
	window.setCentralWidget(central);
	window.resize(1360, 820);

	QString path; // of the open report
	const auto countRows = [=] {
		for (int i = 0; i < tabs->count(); ++i)
			tabs->setTabText(i, QString("%1 (%2)").arg(toLabel(tabs->widget(i)->objectName())).arg(tabs->widget(i)->findChild<QTableView *>()->model()->rowCount()));
	};
	const auto load = [&](const QString &from) {
		QFile file(from);
		QJsonParseError error;
		const QJsonObject report = file.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(file.readAll(), &error).object() : QJsonObject();
		if (!report.contains("checks"))
		{
			QMessageBox::critical(&window, "Build report", QString("%1 is not a report of build_report.py --json\n%2").arg(from, !file.isOpen() ? file.errorString() : error.error ? error.errorString() : QString()));
			return;
		}
		path = QFileInfo(from).absoluteFilePath();
		name->setText(QFileInfo(path).fileName());
		name->setToolTip(path);
		const int current = tabs->currentIndex();
		while (tabs->count())
			delete tabs->widget(0);
		for (auto label = labels.cbegin(); label != labels.cend(); ++label)
		{
			const QString &key = label.key();
			const int level = Levels.indexOf(key.toLower());
			const QString text = level < 0 ? toText(key, key == "generated" ? report[key] : report["logs"][key]) : QString("<b>%1</b>").arg(report["result"][key].toInt());
			label.value()->setText(text + (key == "bytes" ? "" : key == "generated" ? " GMT" : key == "files" ? " logs" : " " + key.toLower()));
		}
		folders->setText(QString("Logs: %1    Pipeline: %2").arg(report["log_dir"].toString(), report["pipeline"].toString()));
		folders->setTextFormat(Qt::PlainText);
		for (const QString &list : keysOf("report", report))
			if (const QJsonArray rows = report[list].toArray(); !rows.isEmpty())
			{
				QWidget *tab = createTab(list, rows, search);
				tab->setObjectName(list);
				tabs->setTabToolTip(tabs->addTab(tab, list), helpOf("report", list));
			}
		countRows();
		tabs->setCurrentIndex(qBound(0, current, tabs->count() - 1));
		window.setWindowTitle(QFileInfo(path).fileName() + " - Build report");
	};
	const auto open = [&] {
		const QString chosen = QFileDialog::getOpenFileName(&window, "Open a report", path, "Reports (*.json)");
		if (!chosen.isEmpty())
			load(chosen);
		return !chosen.isEmpty();
	};
	QObject::connect(button, &QPushButton::clicked, open);
	QObject::connect(search, &QLineEdit::textChanged, tabs, countRows, Qt::QueuedConnection); // once the tabs are filtered
	QObject::connect(new QShortcut(QKeySequence::Open, &window), &QShortcut::activated, open);
	QObject::connect(new QShortcut(Qt::Key_F5, &window), &QShortcut::activated, [&] { load(QString(path)); });
	QObject::connect(new QShortcut(QKeySequence::Find, &window), &QShortcut::activated, search, [=] { search->setFocus(); search->selectAll(); });

	if (argc > 1)
		load(app.arguments()[1]);
	while (path.isEmpty()) // the window is only shown with a report
		if (!open())
			return 0;
	window.show();
	return app.exec();
}
