#include "infrastructure/translationmanager.h"
#include "infrastructure/logger.h"
#include "infrastructure/progressstore.h"
#include "domain/conversionservice.h"
#include "ui/logwindow.h"
#include <QAction>
#include <QMenu>
#include <QCheckBox>
#include <QPlainTextEdit>
#include <QClipboard>
#include <QSettings>
#include "mainwindow.h"
#include "ui/automatongrapheditor.h"
#include "ui/automatoneditor.h"
#include "ui/appicons.h"
#include "ui/contraststyle.h"
#include "ui/mealycelldelegate.h"
#include "ui/widgets/taskimage.h"
#include "ui/widgets/hintsplitter.h"
#include "ui/widgets/workscrollarea.h"
#include <QScrollArea>
#include <QScrollBar>
#include <QBuffer>
#include <QToolButton>
#include "ui/widgets/feedbacklabel.h"
#include <QGraphicsOpacityEffect>
#include <QGraphicsScene>
#include <QGraphicsItem>
#include <QMouseEvent>
#include <QHelpEvent>
#include <QToolTip>
#include <QMenuBar>
#include <QVBoxLayout>

#include <QApplication>
#include <QLabel>
#include <QComboBox>
#include <QLineEdit>
#include <QTableWidget>
#include <QSpinBox>
#include <QTemporaryDir>
#include <QFile>
#include <QFileDialog>
#include <QDir>
#include <QTimer>
#include <QStyle>
#include <QMessageBox>
#include <QInputDialog>
#include <QJsonArray>
#include <QLineF>
#include <QPalette>
#include <QPushButton>
#include <QScreen>
#include <QSet>
#include <QSignalSpy>
#include <QFormLayout>
#include <QGroupBox>
#include <QHeaderView>
#include <QKeySequence>
#include <QStackedWidget>
#include <QTabWidget>
#include <QTest>
#include <QWheelEvent>

#include <cstdlib>
#include <iostream>

struct MessageDialogs : QObject {
    QStringList texts;
    QList<QMessageBox::Icon> icons;
    QList<QMessageBox::StandardButton> stepChoices;
    QStringList stepWarnings;
    QString screenshotPrefix;
    QSet<QString> captured;
    bool eventFilter(QObject* object, QEvent* event) override {
        auto* box = qobject_cast<QMessageBox*>(object);
        if (box && event->type() == QEvent::Show && box->objectName() == "stepChangeDialog") {
            if (stepChoices.isEmpty() || box->icon() != QMessageBox::Warning ||
                box->defaultButton() != box->button(QMessageBox::Cancel)) {
                qFatal("Unexpected step-change warning or unsafe default");
            }
            stepWarnings.append(box->text());
            const auto response = stepChoices.takeFirst();
            QTimer::singleShot(0, box, [box, response] { box->button(response)->click(); });
        }
        if (box && event->type() == QEvent::Show && box->objectName() == "resultMessageDialog") {
            texts.append(box->text()); icons.append(box->icon());
            QTimer::singleShot(0, box, [this, box] {
                if (!screenshotPrefix.isEmpty()) {
                    const QString name = box->icon() == QMessageBox::Information ? ".info-dialog.png" :
                        box->icon() == QMessageBox::Warning ? ".warning-dialog.png" : ".error-dialog.png";
                    if (!captured.contains(name)) {
                        box->grab().save(screenshotPrefix + name);
                        captured.insert(name);
                    }
                }
                box->button(QMessageBox::Close)->click();
            });
        }
        return false;
    }
};
MessageDialogs* dialogs;
QString lastPopupText() { return dialogs->texts.value(dialogs->texts.size() - 1); }

namespace {
void require(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        std::exit(1);
    }
}
}

#include "tests/archivefixture.h"

struct MainWindowTestAccess {
    static void notify(MainWindow& window, const Result& result) { window.showResult(result); }
    static bool autoOpen(MainWindow& window, const QString& directory) { return window.tryOpenArchive(directory); }
    static bool open(MainWindow& window, const QString& path) {
        return window.loadArchive(path, false);
    }
    static bool setup(MainWindow& window, const TrainingVariant& variant) {
        window.m_variants = {variant};
        return window.setupWorkspace(variant);
    }
    static void begin(MainWindow& window) {
        window.selectDirection(ConversionDirection::MooreToMealy);
        window.beginWork();
    }
    static void acceptCounts(MainWindow& window) {
        window.continueWork();
        window.m_workflowTabs->setCurrentIndex(1);
        auto* editor = window.m_sourceEditor;
        editor->findChild<QSpinBox*>("mooreStateCount")->setValue(window.m_currentVariant.moore.states);
        editor->findChild<QSpinBox*>("mooreInputCount")->setValue(window.m_currentVariant.moore.inputs);
        editor->findChild<QSpinBox*>("mooreOutputCount")->setValue(window.m_currentVariant.moore.outputs);
        editor->findChild<QPushButton*>("configureTableButton")->click();
    }
    static QJsonObject progress(MainWindow& window) { return window.progressData(); }
    static bool dirty(MainWindow& window) { return window.hasUnsavedChanges(); }
    static bool save(MainWindow& window, const QString& path) {
        window.m_progressPath = path;
        return window.saveProgress();
    }
    static bool saveAs(MainWindow& window) { return window.saveProgress(true); }
    static void back(MainWindow& window) { window.returnToLanding(); }
    static bool restore(MainWindow& window, const QJsonObject& data, const QString& path = QString()) {
        return window.restoreProgress(data, path);
    }
    static QString html(MainWindow& window) {
        window.m_teacherName->setText("Преподаватель <&>");
        window.m_studentName->setText("Студент"); window.m_group->setText("Группа");
        window.m_recordBook->setText("1234");
        return window.reportHtml();
    }
};

QString hoverHelp(QTableWidget* table, int row, int col) {
    QApplication::processEvents();
    const auto point = table->visualItemRect(table->item(row, col)).center();
    QHelpEvent event(QEvent::ToolTip, point, table->viewport()->mapToGlobal(point));
    QApplication::sendEvent(table->viewport(), &event);
    const auto text = QToolTip::text();
    QToolTip::hideText();
    return text;
}

void requireVisibleAction(QWidget* window, QPushButton* button) {
    require(button && button->isVisible(), "working button remains visible");
    if (!button->visibleRegion().boundingRect().contains(button->rect()))
        qWarning() << "clipped action" << button->objectName() << window->size() << button->geometry()
                   << button->visibleRegion().boundingRect() << button->parentWidget()->size();
    require(button->visibleRegion().boundingRect().contains(button->rect()), "working button is not clipped by a viewport");
    require(button->width() >= button->minimumSizeHint().width() && button->height() >= button->sizeHint().height(),
        "working button retains its full caption and height");
    for (auto* parent = button->parentWidget(); parent; parent = parent->parentWidget()) {
        require(parent->rect().contains(QRect(button->mapTo(parent, QPoint()), button->size())),
            "working button fits every containing widget");
        if (parent == window) break;
    }
}

void requireMatrixHeadersFit(AutomatonEditor* editor) {
    QApplication::processEvents(); QApplication::processEvents();
    auto* matrix = editor->findChild<QTableWidget*>("transitionMatrix");
    QFont font = matrix->horizontalHeader()->font(); font.setBold(true);
    for (int col = 0; col < matrix->columnCount(); ++col)
        require(matrix->columnWidth(col) >= QFontMetrics(font).horizontalAdvance(matrix->horizontalHeaderItem(col)->text()) + 8,
            "matrix state headings fit their full names");
    auto* outputs = editor->findChild<QTableWidget*>("matrixOutputs");
    if (outputs->isVisible()) {
        font = outputs->horizontalHeader()->font(); font.setBold(true);
        for (int col = 0; col < outputs->columnCount(); ++col)
            require(outputs->columnWidth(col) >= QFontMetrics(font).horizontalAdvance(outputs->horizontalHeaderItem(col)->text()) + 8,
                "output table captions fit fully, including bold selected headings");
        require(outputs->viewport()->width() >= outputs->horizontalHeader()->length(),
            "the output table keeps both full columns visible");
    }
}

void testDirectionalWorkflow(const TrainingVariant& task, const Automaton& moore, const Automaton& mealy) {
    QJsonObject source, target;
    for (const auto& automaton : {moore, mealy}) {
        const bool isMoore = automaton.kind == AutomatonKind::Moore;
        AutomatonEditor editor;
        editor.setTask(task, automaton.kind);
        editor.resize(900, 650); editor.show(); QApplication::processEvents();
        QString validationText;
        QObject::connect(&editor, &AutomatonEditor::feedbackRequested, &editor,
            [&](const Result& result) { validationText = result.text(); });
        const QString prefix = isMoore ? "moore" : "mealy";
        const auto instructions = [&](const char* name) { return editor.findChild<QLabel*>(name)->text(); };
        require(instructions("tableInstructions").contains(isMoore ? "над состояниями" : "a1 / y0,y2") &&
            !instructions("tableInstructions").contains(isMoore ? "a1 / y0,y2" : "над состояниями"),
            "table instructions describe only the current automaton kind");
        require(instructions("matrixInstructions").contains(isMoore ? "таблице Y" : "x1 / y0; x2 / -") &&
            !instructions("matrixInstructions").contains(isMoore ? "x1 / y0; x2 / -" : "таблице Y"),
            "matrix instructions describe only the current automaton kind");
        require(instructions("graphInstructions").contains(isMoore ? "по вершине" : "вход и выходы") &&
            !instructions("graphInstructions").contains(isMoore ? "вход и выходы" : "по вершине"),
            "graph instructions describe only the current automaton kind");
        const int states = automaton.states.size();
        editor.findChild<QSpinBox*>(prefix + "StateCount")->setValue(states);
        editor.findChild<QSpinBox*>(prefix + "InputCount")->setValue(automaton.inputs.size());
        editor.findChild<QSpinBox*>(prefix + "OutputCount")->setValue(automaton.outputs.size());
        auto* fields = editor.findChild<QWidget*>("tableCountFields");
        auto* configure = editor.findChild<QPushButton*>("configureTableButton");
        require(fields->mapTo(&editor, QPoint()).x() < configure->mapTo(&editor, QPoint()).x() &&
            fields->height() == configure->height(), "quantities stay left and their Accept button spans all three rows on the right");
        editor.findChild<QPushButton*>("configureTableButton")->click();
        auto* table = editor.findChild<QTableWidget*>("transitionTable");
        const int firstInput = isMoore ? 4 : 2;
        table->item(firstInput, 0)->setText("draft input");
        editor.findChild<QPushButton*>("changeTableCountsButton")->click();
        require(editor.findChild<QWidget*>("tableEditView")->isHidden() &&
            !editor.findChild<QWidget*>("tableCountSetup")->isHidden(), "Change counts restores the setup mode and hides all table controls");
        AutomatonEditor pending;
        pending.setTask(task, automaton.kind); pending.fromJson(editor.toJson());
        require(!pending.findChild<QWidget*>("tableCountSetup")->isHidden() &&
            pending.findChild<QTableWidget*>("transitionTable")->item(firstInput, 0)->text() == "draft input",
            "a saved quantity-editing mode preserves hidden table drafts");
        configure->click();
        require(editor.findChild<QWidget*>("tableCountSetup")->isHidden() && table->item(firstInput, 0)->text() == "draft input",
            "reaccepting the same quantities restores the draft without clearing it");
        auto outputText = [&](const QSet<int>& outputs) {
            QStringList names;
            for (int index : outputs) names.append(automaton.outputs[index]);
            names.sort();
            return names.isEmpty() ? QString("-") : names.join(", ");
        };
        const int inputRow = isMoore ? 4 : 2;
        for (int input = 0; input < automaton.inputs.size(); ++input) {
            table->item(inputRow + input, 0)->setText(automaton.inputs[input]);
            for (int state = 0; state < states; ++state) {
                const auto* edge = automaton.transition(state, input);
                if (edge)
                    table->item(inputRow + input, state + 1)->setText(automaton.states[edge->to] +
                        (isMoore ? QString() : " / " + outputText(edge->outputs)));
            }
        }
        if (isMoore)
            for (int state = 0; state < states; ++state)
                table->item(1, state + 1)->setText(outputText(automaton.mooreOutputs[state]));
        const auto tableDraft = table->item(inputRow + 2, 2)->text();
        table->item(inputRow + 2, 2)->setText(isMoore ? "a1" : "a1/y1");
        editor.findChild<QPushButton*>("acceptTableButton")->click();
        require(!editor.toJson().value("tableAccepted").toBool() && validationText == "Данные заполнены неверно.",
            "table rejects an extra unobserved transition despite the matching reaction");
        table->item(inputRow + 2, 2)->setText(tableDraft);
        editor.findChild<QPushButton*>("acceptTableButton")->click();
        require(editor.toJson().value("tableAccepted").toBool(), "table accepts the terminal Moore observation for each automaton kind");

        editor.findChild<QSpinBox*>("matrixDimensionEdit")->setValue(states);
        editor.findChild<QPushButton*>("configureMatrixButton")->click();
        auto* matrix = editor.findChild<QTableWidget*>("transitionMatrix");
        for (int from = 0; from < states; ++from)
            for (int to = 0; to < states; ++to) {
                QStringList labels;
                for (const auto& edge : automaton.transitions)
                    if (edge.from == from && edge.to == to)
                        labels.append(automaton.inputs[edge.input] +
                            (isMoore ? QString() : " / " + outputText(edge.outputs)));
                if (!labels.isEmpty()) matrix->item(from, to)->setText(labels.join(isMoore ? ", " : "; "));
            }
        if (isMoore) {
            auto* outputs = editor.findChild<QTableWidget*>("matrixOutputs");
            for (int state = 0; state < states; ++state)
                outputs->item(state, 1)->setText(outputText(automaton.mooreOutputs[state]));
        }
        const auto matrixDraft = matrix->item(1, 1)->text();
        matrix->item(1, 1)->setText(isMoore ? "x3" : "x3/y1");
        editor.findChild<QPushButton*>("acceptMatrixButton")->click();
        require(!editor.toJson().value("matrixAccepted").toBool() && validationText == "Данные заполнены неверно.",
            "matrix independently rejects an extra unobserved transition");
        matrix->item(1, 1)->setText(matrixDraft);
        editor.findChild<QPushButton*>("acceptMatrixButton")->click();
        require(editor.toJson().value("matrixAccepted").toBool(), "matrix accepts the same terminal Moore observation");

        QJsonArray vertices, edges;
        for (int state = 0; state < states; ++state)
            vertices.append(QJsonObject{{"id", state}, {"label", automaton.states[state] +
                (isMoore ? " / " + outputText(automaton.mooreOutputs[state]) : QString())},
                {"x", 160 + 220 * state}, {"y", 160}});
        for (const auto& edge : automaton.transitions)
            edges.append(QJsonObject{{"from", edge.from}, {"to", edge.to},
                {"label", automaton.inputs[edge.input] + (isMoore ? QString() : " / " + outputText(edge.outputs))}});
        auto* graph = editor.findChild<AutomatonGraphEditor*>();
        auto extraEdges = edges;
        extraEdges.append(QJsonObject{{"from", 1}, {"to", 1}, {"label", isMoore ? "x3" : "x3/y1"}});
        require(graph->fromJson(QJsonObject{{"vertices", vertices}, {"edges", extraEdges}}), "restore graph with an extra edge");
        editor.findChild<QPushButton*>("acceptGraphButton")->click();
        require(!editor.completed() && validationText == "Данные заполнены неверно.",
            "graph independently rejects an extra unobserved transition");
        require(graph->fromJson(QJsonObject{{"vertices", vertices}, {"edges", edges}}), "restore the example's graph");
        editor.findChild<QPushButton*>("acceptGraphButton")->click();
        require(editor.completed(), "graph accepts the same terminal Moore observation");
        (automaton.kind == task.sourceKind() ? source : target) = editor.toJson();
    }
    QTemporaryDir directory;
    const auto archivePath = directory.filePath("terminal.m2m");
    QFile file(archivePath); require(file.open(QIODevice::WriteOnly), "open terminal workflow archive");
    auto root = trainingArchiveJson(); root.insert("variants", QJsonArray{trainingVariantJson(task)});
    file.write(makeCompatibleArchive(root)); file.close();
    const QJsonObject progress{{"archivePath", archivePath}, {"variantNumber", task.number},
        {"introCompleted", true}, {"source", source}, {"target", target}};
    const auto progressPath = directory.filePath("terminal." + ProgressStore::suffix());
    QJsonObject loaded;
    require(ProgressStore::write(progressPath, progress).ok() && ProgressStore::read(progressPath, &loaded).ok(),
        "save and reopen the terminal Moore workflow");
    MainWindow restored;
    require(MainWindowTestAccess::restore(restored, loaded, progressPath) &&
        restored.findChild<AutomatonEditor*>("sourceEditor")->completed() &&
        restored.findChild<AutomatonEditor*>("targetEditor")->completed(),
        "reopening the work retains acceptance of all six representations");
    require(restored.findChild<QPushButton*>(task.direction == ConversionDirection::MooreToMealy
        ? "mooreToMealyButton" : "mealyToMooreButton")->isChecked(),
        "opening the work activates its conversion direction");
    restored.findChild<QStackedWidget*>()->setCurrentIndex(1);
    restored.show(); restored.resize(1000, 750); QApplication::processEvents();
    auto* workflow = restored.findChild<QTabWidget*>("workflowTabs");
    auto* sourceEditor = restored.findChild<AutomatonEditor*>("sourceEditor");
    auto* targetEditor = restored.findChild<AutomatonEditor*>("targetEditor");
    auto* previous = restored.findChild<QPushButton*>("previousStepButton");
    auto* save = restored.findChild<QPushButton*>("saveStepButton");
    auto* next = restored.findChild<QPushButton*>("nextStepButton");
    const auto step = [&] {
        if (workflow->currentIndex() == 0) return 0;
        if (workflow->currentIndex() == 3) return 7;
        return 1 + (workflow->currentIndex() - 1) * 3 +
            (workflow->currentIndex() == 1 ? sourceEditor : targetEditor)->currentStage();
    };
    const auto sourceAnswers = sourceEditor->answerData();
    const auto targetAnswers = targetEditor->answerData();
    for (int expected = 0; expected <= 7; ++expected) {
        QApplication::processEvents();
        require(step() == expected, "Next visits variant, source representations, target representations and report in order");
        for (auto* button : {previous, save, next}) requireVisibleAction(&restored, button);
        require(previous->mapTo(&restored, QPoint()).x() < save->mapTo(&restored, QPoint()).x() &&
            save->mapTo(&restored, QPoint()).x() < next->mapTo(&restored, QPoint()).x(),
            "bottom navigation keeps Back, Save, Next in order");
        require(next->isEnabled() == (expected < 7), "Next ends at the report");
        if (expected < 7) next->click();
    }
    save->click();
    QJsonObject savedByButton;
    require(ProgressStore::read(progressPath, &savedByButton).ok() && savedByButton == MainWindowTestAccess::progress(restored),
        "the bottom Save button writes the complete work to m2ms");
    for (int expected = 6; expected >= 0; --expected) {
        previous->click();
        require(step() == expected, "Back retraces every representation across automata");
    }
    require(sourceEditor->completed() && targetEditor->completed() &&
        sourceEditor->answerData() == sourceAnswers && targetEditor->answerData() == targetAnswers,
        "navigation preserves all accepted answers");
    previous->click();
    require(restored.findChild<QStackedWidget*>()->currentIndex() == 0,
        "Back from variant selection returns to the conversion choice");
    require(MainWindowTestAccess::restore(restored, loaded, progressPath), "reopen the work after navigation");
    const QString opposite = directory.filePath(task.direction == ConversionDirection::MooreToMealy ? "wrong.mimu" : "wrong.mumi");
    require(!MainWindowTestAccess::restore(restored, loaded, opposite) &&
        restored.findChild<AutomatonEditor*>("sourceEditor")->completed(),
        "a mismatched extension is rejected without replacing the current work");
    auto* title = restored.findChild<HintSplitter*>("startAssignment");
    require(qobject_cast<QGroupBox*>(title->widget(0))->title().contains(task.sourceKind() == AutomatonKind::Moore ? "Мура" : "Мили"),
        "assignment title follows the source automaton kind");
}

void testDirectionalWorkflows() {
    auto task = terminalMooreVariant();
    auto moore = terminalMooreAutomaton();
    Automaton mealy;
    require(ConversionService::convert(moore, &mealy), "build Mealy fixture");
    testDirectionalWorkflow(task, moore, mealy);
    const auto forward = task.reaction;
    task.direction = ConversionDirection::MealyToMoore;
    task.reaction.clear();
    for (int i = 0; i + 1 < forward.size(); ++i)
        task.reaction.append({forward[i].input, forward[i + 1].outputs});
    require(ConversionService::convert(mealy, &moore), "build converted Moore fixture");
    moore.states.clear();
    for (int i = 0; i < moore.mooreOutputs.size(); ++i) moore.states.append(QString("a%1").arg(i));
    task.moore.states = moore.states.size();
    task.moore.transitions = moore.transitions.size();
    testDirectionalWorkflow(task, moore, mealy);
}

void testOpeningDirectionalWorkFiles() {
    QDir().mkpath(ProgressStore::workDirectory());
    QTemporaryDir directory(QDir(ProgressStore::workDirectory()).filePath("test-XXXXXX"));
    require(directory.isValid(), "create a temporary Work subfolder");
    auto forward = terminalMooreVariant();
    auto reverse = forward;
    reverse.number = 8; reverse.direction = ConversionDirection::MealyToMoore;
    reverse.reaction.clear();
    for (int i = 0; i + 1 < forward.reaction.size(); ++i)
        reverse.reaction.append({forward.reaction[i].input, forward.reaction[i + 1].outputs});
    const auto databasePath = directory.filePath("database.db");
    makeVariantDatabase(databasePath, {forward, reverse});
    MainWindow window;
    window.show(); QApplication::processEvents();
    for (const auto& task : {forward, reverse}) {
        const auto path = directory.filePath("work." + ProgressStore::suffix());
        const QJsonObject data{{"archivePath", databasePath}, {"variantNumber", task.number}, {"introCompleted", true}};
        require(ProgressStore::write(path, data).ok(), "write a directional work file");
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QFileDialog*>();
            require(dialog && dialog->directory().absolutePath() == ProgressStore::workDirectory() &&
                dialog->nameFilters() == QStringList{"Работа M2MConvertor (*.m2ms)"},
                "Open starts in Work and offers only m2ms");
            dialog->selectFile(path);
            require(QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection), "select the saved work");
        });
        window.findChild<QPushButton*>("openProgressButton")->click();
        QApplication::processEvents();
        require(window.windowTitle() == "M2MConvertor - work.m2ms",
            "opening a saved work uses its filename and a clean title");
        const bool moore = task.direction == ConversionDirection::MooreToMealy;
        require(window.findChild<QPushButton*>(moore ? "mooreToMealyButton" : "mealyToMooreButton")->isChecked() &&
            window.findChild<QTabWidget*>("workflowTabs")->tabText(1) == (moore ? "Автомат Мура" : "Автомат Мили"),
            "opening a m2ms work file activates its source automaton without a prior direction selection");
        const auto legacyPath = directory.filePath(moore ? "old.mumi" : "old.mimu");
        require(ProgressStore::write(legacyPath, data).ok() && MainWindowTestAccess::restore(window, data, legacyPath),
            "open a legacy work file with its original extension");
        QFile legacy(legacyPath);
        require(legacy.open(QIODevice::ReadOnly), "read the original legacy file");
        const auto original = legacy.readAll(); legacy.close();
        const auto modernPath = ProgressStore::savePath(legacyPath);
        require(MainWindowTestAccess::save(window, legacyPath) && QFileInfo::exists(modernPath) &&
            window.windowTitle() == "M2MConvertor - old.m2ms",
            "saving either legacy direction displays the new m2ms filename");
        require(legacy.open(QIODevice::ReadOnly) && legacy.readAll() == original,
            "saving leaves the legacy file unchanged");
        legacy.close();
        require(MainWindowTestAccess::restore(window, data, legacyPath), "reopen the legacy work file");
        QFile modern(modernPath); require(modern.open(QIODevice::ReadOnly), "read the converted work file");
        const auto converted = modern.readAll(); modern.close();
        QTimer::singleShot(0, &window, [&] {
            auto* dialog = window.findChild<QFileDialog*>();
            require(dialog, "saving legacy work asks before replacing an existing m2ms file");
            dialog->reject();
        });
        require(!MainWindowTestAccess::save(window, legacyPath), "cancelling the destination leaves work open");
        require(modern.open(QIODevice::ReadOnly) && modern.readAll() == converted,
            "an existing converted file is not overwritten without confirmation");
        modern.close();
        require(QFile::remove(modernPath), "remove converted fixture between directions");
    }
}

void testAutomaticDatabaseSelection() {
    QTemporaryDir directory;
    MainWindow window;
    window.findChild<QPushButton*>("mooreToMealyButton")->click();
    auto* open = window.findChild<QPushButton*>("openArchiveButton");
    require(open->isHidden(), "manual database selection starts hidden before automatic discovery");
    require(!MainWindowTestAccess::autoOpen(window, directory.path()) && !open->isHidden(),
        "manual selection appears when automatic discovery finds no database");
    auto root = trainingArchiveJson();
    QFile archive(directory.filePath("Учебная база.M2M")); require(archive.open(QIODevice::WriteOnly), "write an archive with a custom name");
    archive.write(makeCompatibleArchive(root)); archive.close();
    makeVariantDatabase(directory.filePath("database.db"), {trainingVariant()});
    require(!MainWindowTestAccess::autoOpen(window, directory.path()) && !open->isHidden(),
        "automatic opening ignores other m2m names and database.db");
    {
        QFile broken(directory.filePath("BazaVar.m2m")); require(broken.open(QIODevice::WriteOnly), "write an invalid default database");
        broken.write("invalid");
    }
    require(!MainWindowTestAccess::autoOpen(window, directory.path()) && !open->isHidden(),
        "a corrupt BazaVar does not fall back to differently named archives");
    QFile standard(directory.filePath("BazaVar.m2m"));
    require(standard.open(QIODevice::WriteOnly | QIODevice::Truncate), "write the standard variant base");
    standard.write(makeCompatibleArchive(root)); standard.close();
    require(MainWindowTestAccess::autoOpen(window, directory.path()) && open->isHidden() &&
        window.findChild<QLabel*>("archiveSummary")->text().contains("BazaVar.m2m"),
        "automatic opening loads BazaVar and hides manual selection after success");
    require(QFile::remove(directory.filePath("BazaVar.m2m")), "remove the standard database fixture");
    auto reverse = trainingVariant(); reverse.direction = ConversionDirection::MealyToMoore;
    makeVariantDatabase(directory.filePath("BazaVar.m2m"), {reverse});
    MainWindow unsuitable;
    unsuitable.findChild<QPushButton*>("mooreToMealyButton")->click();
    require(!MainWindowTestAccess::autoOpen(unsuitable, directory.path()) &&
        !unsuitable.findChild<QPushButton*>("openArchiveButton")->isHidden(),
        "a BazaVar without the selected direction also exposes the manual choice");
    const auto previous = QDir::currentPath();
    require(QDir::setCurrent(directory.path()), "switch current directory for discovery test");
    QTemporaryDir executableDirectory;
    MainWindow other;
    other.findChild<QPushButton*>("mooreToMealyButton")->click();
    require(!MainWindowTestAccess::autoOpen(other, executableDirectory.path()),
        "discovery uses its executable directory rather than the current working directory");
    require(QDir::setCurrent(previous), "restore current directory");
    auto* action = window.findChild<QAction*>("openArchiveAction");
    require(action && action->isEnabled() && action->isVisible() && action->associatedObjects().size() > 0,
        "the File menu can open another database after automatic discovery succeeds");
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = window.findChild<QFileDialog*>();
        require(dialog && dialog->directory().absolutePath() == QCoreApplication::applicationDirPath(),
            "the File menu opens the database chooser beside the executable");
        dialog->selectFile(directory.filePath("Учебная база.M2M"));
        require(QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection), "choose a database through File");
    });
    action->trigger();
    require(open->isHidden(), "a successful manual choice keeps the fallback button hidden");
}

void testDefaultWorkDirectory() {
    const auto expected = QDir(QCoreApplication::applicationDirPath()).filePath("work");
    require(ProgressStore::workDirectory() == expected && QDir().mkpath(expected),
        "work uses a lowercase folder beside the executable");
    QTemporaryDir directory(QDir(expected).filePath("test-save-XXXXXX")), unrelated;
    require(directory.isValid() && unrelated.isValid(), "create directories for the default save test");
    const auto previous = QDir::currentPath();
    require(QDir::setCurrent(unrelated.path()), "save from another current working directory");
    MainWindow window;
    require(MainWindowTestAccess::setup(window, trainingVariant()), "start a draft work");
    const auto destination = directory.filePath("draft.m2ms");
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = window.findChild<QFileDialog*>();
        require(dialog && dialog->directory().absolutePath() == expected &&
            dialog->selectedFiles().value(0) == QDir(expected).filePath("variant-7.m2ms"),
            "first save suggests work/variant-7.m2ms independently of the working directory");
        dialog->selectFile(destination);
        require(QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection), "save the draft work");
    });
    require(MainWindowTestAccess::save(window, QString()) && QFileInfo::exists(destination) &&
        window.windowTitle() == "M2MConvertor - draft.m2ms", "the title shows the chosen name after the first save");
    auto* source = window.findChild<AutomatonEditor*>("sourceEditor");
    source->findChild<QSpinBox*>("mooreStateCount")->setValue(3);
    QApplication::processEvents();
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = window.findChild<QFileDialog*>();
        require(dialog && dialog->directory().absolutePath() == expected, "Save As also starts in work");
        dialog->reject();
    });
    require(!MainWindowTestAccess::saveAs(window) && window.windowTitle() == "M2MConvertor - draft.m2ms*",
        "cancelling Save As keeps the old filename and asterisk");
    const auto copy = directory.filePath("renamed.m2ms");
    QTimer::singleShot(0, &window, [&] {
        auto* dialog = window.findChild<QFileDialog*>();
        require(dialog, "Save As opens a selection dialog");
        dialog->selectFile(copy);
        require(QMetaObject::invokeMethod(dialog, "accept", Qt::DirectConnection), "save a copy of the draft");
    });
    require(MainWindowTestAccess::saveAs(window) && QFileInfo::exists(copy) &&
        window.windowTitle() == "M2MConvertor - renamed.m2ms", "Save As updates the title to the new filename");
    require(QDir::setCurrent(previous), "restore the working directory after saving");
}

void testReactionWorkflow(MainWindow& window, const QString& screenshot) {
    window.activateWindow(); window.raise(); QApplication::processEvents();
    QTemporaryDir temporary;
    auto variant = trainingVariantJson();
    const QJsonObject counts{{"states", 1}, {"inputs", 1}, {"outputs", 1}};
    variant.insert("mealy", counts); variant.insert("moore", counts);
    variant.insert("reaction", QJsonArray{QJsonObject{{"input", "x9"}, {"outputs", QJsonArray{"y4"}}}});
    auto blocked = variant; blocked.insert("number", 1); blocked.insert("type", "MealyToMoore");
    auto root = trainingArchiveJson(); root.insert("variants", QJsonArray{blocked, variant});
    const auto archivePath = temporary.filePath("tasks.m2m");
    QFile file(archivePath); require(file.open(QIODevice::WriteOnly), "archive opens");
    file.write(makeCompatibleArchive(root)); file.close();
    require(MainWindowTestAccess::open(window, archivePath), "new archive opens");
    require(window.findChild<QLabel*>("archiveSummary")->text().contains("tasks.m2m") &&
        window.findChild<QLabel*>("archiveSummary")->text().contains("вариантов: 2"),
        "archive card shows the filename and number of variants");
    MainWindowTestAccess::begin(window);
    QApplication::processEvents();
    QApplication::processEvents();
    QApplication::processEvents();
    auto* workflow = window.findChild<QTabWidget*>("workflowTabs");
    auto* source = window.findChild<AutomatonEditor*>("sourceEditor");
    auto* target = window.findChild<AutomatonEditor*>("targetEditor");
    auto* table = source->findChild<QTableWidget*>("transitionTable");
    require(workflow->widget(0)->findChildren<QSpinBox*>().size() == 1 &&
        window.findChild<QSpinBox*>("variantNumber")->value() == 7,
        "variant selection has a numeric variant field without automaton count fields");
    require(!window.findChild<HintSplitter*>("startAssignment")->isVisible() && table->rowCount() == 0,
        "the assignment is hidden until the variant is accepted");
    require(qobject_cast<QGroupBox*>(window.findChild<HintSplitter*>("startAssignment")->widget(1))->title() ==
        "Пояснения к работе", "start work area is titled Explanations");
    require(window.screen()->availableGeometry().contains(window.frameGeometry()), "opening a task keeps the frame on screen");
    if (!screenshot.isEmpty()) window.grab().save(screenshot + ".compact-start.png");
    window.findChild<QPushButton*>("continueWorkButton")->click();
    require(workflow->currentIndex() == 0 && workflow->isTabEnabled(1) && table->rowCount() == 0 &&
        window.findChild<HintSplitter*>("startAssignment")->isVisible() &&
        window.findChild<HintSplitter*>("startAssignment")->orientation() == Qt::Vertical,
        "Accept reveals the vertical assignment and unlocks Moore without building a table");
    QApplication::processEvents(); QApplication::processEvents();
    auto* assignment = window.findChild<HintSplitter*>("startAssignment");
    require(assignment->widget(0)->geometry().bottom() < assignment->widget(1)->geometry().top(),
        "the theory image is above the instructions");
    auto* assignmentInstructions = window.findChild<QLabel*>("workInstructions");
    require(assignmentInstructions->isVisible() && assignmentInstructions->visibleRegion().boundingRect().contains(assignmentInstructions->rect()) &&
        assignmentInstructions->height() >= assignmentInstructions->heightForWidth(assignmentInstructions->width()) &&
        assignmentInstructions->text().contains("латинские буквы (английский алфавит)"),
        "the complete assignment hint remains visible below the theory image");
    auto* theoryImage = window.findChild<TaskImage*>("startTaskImage");
    require(theoryImage->visibleRegion().boundingRect().contains(theoryImage->imageRect()),
        "the complete theory image fits inside the visible assignment panel");
    if (!screenshot.isEmpty()) window.grab().save(screenshot + ".variant-accepted.png");
    workflow->setCurrentIndex(1);
    auto* sourceStates = source->findChild<QSpinBox*>("mooreStateCount");
    sourceStates->setValue(2);
    source->findChild<QSpinBox*>("mooreInputCount")->setValue(1);
    source->findChild<QSpinBox*>("mooreOutputCount")->setValue(1);
    if (!screenshot.isEmpty()) {
        QApplication::processEvents(); window.grab().save(screenshot + ".count-setup.png");
    }
    source->findChild<QPushButton*>("configureTableButton")->click();
    require(table->rowCount() == 0, "incorrect Moore counts do not build a table");
    {
        MainWindow draft;
        require(MainWindowTestAccess::restore(draft, MainWindowTestAccess::progress(window)), "unbuilt Moore setup restores");
        auto* restoredSource = draft.findChild<AutomatonEditor*>("sourceEditor");
        require(restoredSource->findChild<QSpinBox*>("mooreStateCount")->value() == 2 &&
            restoredSource->findChild<QTableWidget*>("transitionTable")->rowCount() == 0,
            "Moore count draft remains unbuilt after restoring");
    }
    workflow->setCurrentIndex(0); QApplication::processEvents();
    window.resize(1100, 820); QApplication::processEvents();
    if (!screenshot.isEmpty()) {
        QApplication::processEvents(); window.grab().save(screenshot + ".start.png");
    }
    MainWindowTestAccess::acceptCounts(window);
    require(!source->findChild<QLineEdit*>("inputSignals") && table->rowCount() == 5 &&
        table->columnCount() == 2 && table->item(3, 1)->text() == "a0" &&
        !(table->item(3, 1)->flags() & Qt::ItemIsEditable) &&
        table->item(4, 0)->text().isEmpty() && table->item(4, 1)->text() == "-",
        "table auto-generates canonical header, blank input and absent transitions");
    const auto answersBeforeHelp = source->answerData();
    require(hoverHelp(table, 4, 0) == "Пример ввода: «x0», «x2», «x9»" && hoverHelp(table, 1, 1).startsWith("Пример ввода: ") &&
        hoverHelp(table, 4, 1) == "Пример ввода: «a0», «a2», «-»", "Moore cell hints quote each input example");
    require(source->answerData() == answersBeforeHelp, "hovering never changes answers");
    table->editItem(table->item(4, 0)); QApplication::processEvents();
    auto* freeInput = table->findChild<QLineEdit*>();
    require(freeInput && !freeInput->validator(), "Moore input has no typing validator");
    QTest::keyClicks(freeInput, "bad @ input"); QTest::keyClick(freeInput, Qt::Key_Return); QApplication::processEvents();
    require(table->item(4, 0)->text() == "bad @ input", "invalid drafts are saved unchanged");
    table->editItem(table->item(4, 0)); QApplication::processEvents();
    for (auto* edit : table->findChildren<QLineEdit*>()) {
        if (!edit->isVisible()) continue;
        edit->clear(); QTest::keyClick(edit, Qt::Key_Return); break;
    }
    QApplication::processEvents();
    require(table->item(4, 0)->text() == "-", "cleared single field becomes dash on commit");
    window.findChild<QPushButton*>("nextStepButton")->click();
    require(!source->toJson().value("tableAccepted").toBool() &&
        source->currentStage() == 0 && lastPopupText() == "Данные заполнены неверно.",
        "Next validates input and stays on the current stage when it is invalid");
    table->item(1, 1)->setText("y4"); table->item(4, 0)->setText("x9");
    if (!screenshot.isEmpty()) {
        QApplication::processEvents(); window.grab().save(screenshot + ".table.png");
    }
    table->item(4, 1)->setText(" ");
    source->findChild<QPushButton*>("acceptTableButton")->click();
    require(table->item(4, 1)->text() == "-", "empty Moore cell normalizes on Accept");
    require(!source->toJson().value("tableAccepted").toBool() && lastPopupText() == "Данные заполнены неверно.",
        "a table with the correct reaction but too few transitions is rejected");
    table->item(4, 1)->setText("a0");
    source->findChild<QPushButton*>("acceptTableButton")->click();
    require(source->toJson().value("tableAccepted").toBool(), "table with final loop is also accepted");
    auto* matrix = source->findChild<QTableWidget*>("transitionMatrix");
    auto* outputs = source->findChild<QTableWidget*>("matrixOutputs");
    auto* dimension = source->findChild<QSpinBox*>("matrixDimensionEdit");
    auto* build = source->findChild<QPushButton*>("configureMatrixButton");
    auto* clear = source->findChild<QPushButton*>("clearMatrixButton");
    require(matrix->rowCount() == 0 && outputs->rowCount() == 0 && dimension->value() == 0 && !clear->isEnabled(),
        "matrix waits for the user's dimension instead of building from the table");
    auto* numericEdit = dimension->findChild<QLineEdit*>();
    numericEdit->selectAll(); QTest::keyClicks(numericEdit, "abc");
    require(!numericEdit->text().contains("abc"), "matrix dimension rejects letters");
    for (const int invalid : {0, 2}) {
        dimension->setValue(invalid); build->click();
        require(matrix->rowCount() == 0, "invalid or mismatched dimensions do not create a matrix");
    }
    {
        MainWindow draft;
        require(MainWindowTestAccess::restore(draft, MainWindowTestAccess::progress(window)), "work waiting for a matrix dimension restores");
        auto* restoredEditor = draft.findChild<AutomatonEditor*>("sourceEditor");
        require(restoredEditor->findChild<QTableWidget*>("transitionMatrix")->rowCount() == 0 &&
            restoredEditor->findChild<QSpinBox*>("matrixDimensionEdit")->value() == 2, "restoring does not auto-build an unfinished matrix");
        auto* restoredInput = restoredEditor->findChild<QTableWidget*>("transitionTable")->item(4, 0);
        dialogs->stepChoices.append(QMessageBox::Yes);
        restoredInput->setText("x8");
        require(dialogs->stepChoices.isEmpty() && restoredInput->text() == "x8" &&
            restoredEditor->findChild<QSpinBox*>("matrixDimensionEdit")->value() == 0,
            "a dimension draft alone triggers the warning and is cleared");
    }
    dimension->setValue(1);
    require(MainWindowTestAccess::save(window, temporary.filePath("dimension.m2ms")), "save an unbuilt matrix draft");
    numericEdit->setFocus(); QTest::keyClick(numericEdit, Qt::Key_Return);
    QApplication::processEvents();
    require(window.windowTitle() == "M2MConvertor - dimension.m2ms*", "building the saved dimension marks the title modified");
    require(hoverHelp(matrix, 0, 0).startsWith("Пример ввода: ") && hoverHelp(outputs, 0, 1).contains("y1, y2"),
        "Moore matrices show separate edge-input and output examples");
    require(hoverHelp(source->findChild<QTableWidget*>("matrixReference"), 4, 1) == "Не редактируется",
        "reference tables use the same short input examples");
    require(matrix->item(0, 0)->text() == "-", "matrix defaults to no transitions");
    outputs->item(0, 1)->setText("y4");
    matrix->selectAll(); outputs->selectAll();
    requireMatrixHeadersFit(source);
    const auto normalFont = source->font();
    auto largeFont = normalFont; largeFont.setPointSize(qMax(14, normalFont.pointSize() + 3));
    source->setFont(largeFont); requireMatrixHeadersFit(source);
    source->setFont(normalFont); requireMatrixHeadersFit(source);
    build->click();
    require(outputs->item(0, 1)->text() == "y4", "accepting the same dimension preserves entered cells");
    matrix->item(0, 0)->setText("x9"); clear->click();
    require(matrix->rowCount() == 1 && matrix->item(0, 0)->text() == "-" && outputs->item(0, 1)->text() == "-",
        "Clear resets both matrices while keeping their dimension");
    outputs->item(0, 1)->setText("y4");
    matrix->item(0, 0)->setText("x9");
    bool a = false, y = false;
    for (auto* label : source->findChildren<QLabel*>()) { a |= label->text() == "A ="; y |= label->text() == "Y ="; }
    require(a && y && target->findChild<QLabel*>("matrixCaption")->text() == "B =",
        "Moore and Mealy matrices have the A, Y and B captions");
    if (!screenshot.isEmpty()) {
        QApplication::processEvents(); window.grab().save(screenshot + ".matrix.png");
        const auto dark = QApplication::palette();
        QApplication::setPalette(QApplication::style()->standardPalette());
        QApplication::processEvents(); window.grab().save(screenshot + ".matrix-light.png");
        QApplication::setPalette(dark);
    }
    source->findChild<QPushButton*>("acceptMatrixButton")->click();
    require(source->toJson().value("matrixAccepted").toBool(), "matrix is checked independently without inheriting final loop");
    auto* graph = source->findChild<AutomatonGraphEditor*>();
    require(MainWindowTestAccess::save(window, temporary.filePath("graph-draft.m2ms")), "save before drawing the graph");
    graph->createVertex(); graph->createVertex();
    QApplication::processEvents();
    require(graph->vertices().size() == 2 && window.windowTitle() == "M2MConvertor - graph-draft.m2ms*",
        "adding vertices marks the graph draft modified");
    auto data = graph->toJson(); auto vertices = data.value("vertices").toArray();
    auto first = vertices[0].toObject(); first.insert("label", "a0 / y4"); vertices[0] = first;
    data.insert("vertices", vertices);
    data.insert("edges", QJsonArray{QJsonObject{{"from", first.value("id")}, {"to", first.value("id")}, {"label", "x9"}}});
    QString error;
    require(graph->fromJson(data, &error), "graph draft restores");
    source->findChild<QPushButton*>("acceptGraphButton")->click();
    require(source->completed() && workflow->isTabEnabled(2), "graph with extra unobserved state is accepted by reaction");
    auto* graphReference = source->findChild<QTableWidget*>("graphReference");
    require(graphReference && graphReference->item(4, 0)->text() == "x9" &&
        graphReference->item(4, 1)->text() == "a0" &&
        graphReference->editTriggers() == QAbstractItemView::NoEditTriggers,
        "graph shows the accepted table as read-only reference");
    auto* instructions = source->findChild<QLabel*>("graphInstructions");
    QApplication::processEvents();
    require(instructions->geometry().top() > graph->geometry().bottom(), "graph instructions do not overlap the canvas");
    auto* divider = source->findChild<HintSplitter*>("graphHint");

    require(divider && !source->findChild<QToolButton*>("graphHintToggle"), "hint uses a splitter without a toggle button");
    auto* workArea = divider->widget(1)->findChild<WorkScrollArea*>();
    require(workArea && workArea->verticalScrollBar()->maximum() == 0 &&
        workArea->horizontalScrollBar()->maximum() == 0,
        "instructions and acceptance remain visible without outer scrolling in a regular window");
    if (!screenshot.isEmpty()) {
        QApplication::processEvents(); window.grab().save(screenshot + ".graph-reference.png");
    }
    divider->setExpanded(false); QApplication::processEvents();
    require(divider->hintExtent() == 0 && source->completed(), "hiding graph reference keeps acceptance");
    auto* t = target->findChild<QTableWidget*>("transitionTable");
    require(t->rowCount() == 0 && !target->findChild<QPushButton*>("acceptTableButton")->isEnabled(),
        "Mealy table waits for all three numeric counts");
    auto* states = target->findChild<QSpinBox*>("mealyStateCount");
    auto* inputs = target->findChild<QSpinBox*>("mealyInputCount");
    auto* outputsCount = target->findChild<QSpinBox*>("mealyOutputCount");
    states->setValue(2); inputs->setValue(1); outputsCount->setValue(1);
    target->findChild<QPushButton*>("configureTableButton")->click();
    require(t->rowCount() == 0, "mismatched Mealy counts do not build a table");
    states->setValue(1); inputs->setValue(2);
    target->findChild<QPushButton*>("configureTableButton")->click();
    require(t->rowCount() == 0, "Mealy input count is checked before building");
    inputs->setValue(1); outputsCount->setValue(2);
    target->findChild<QPushButton*>("configureTableButton")->click();
    require(t->rowCount() == 0, "Mealy output count is checked before building");
    states->setValue(2); outputsCount->setValue(1);
    {
        MainWindow draft;
        require(MainWindowTestAccess::restore(draft, MainWindowTestAccess::progress(window)), "unbuilt Mealy setup restores");
        auto* restoredTarget = draft.findChild<AutomatonEditor*>("targetEditor");
        require(restoredTarget->findChild<QSpinBox*>("mealyStateCount")->value() == 2 &&
            restoredTarget->findChild<QTableWidget*>("transitionTable")->rowCount() == 0, "Mealy setup draft remains unbuilt after restoring");
    }
    states->setValue(1); target->findChild<QPushButton*>("configureTableButton")->click();
    t->item(2, 0)->setText("x9");
    target->findChild<QPushButton*>("configureTableButton")->click();
    require(t->item(2, 0)->text() == "x9", "accepting unchanged Mealy counts preserves entered cells");
    target->findChild<QPushButton*>("clearTableButton")->click();
    require(t->item(2, 0)->text().isEmpty() && t->item(2, 1)->text() == "-/-" && states->value() == 1,
        "clearing a Mealy table keeps its accepted dimensions");
    require(t->item(2, 1)->text() == "-/-", "Mealy transitions default to -/-");
    workflow->setCurrentIndex(2); QApplication::processEvents();
    require(hoverHelp(t, 2, 1).startsWith("Пример ввода: ") && hoverHelp(t, 2, 1).contains("-/-"),
        "Mealy table explains both sides and the absent transition format");
    t->item(2, 0)->setText("x9");
    t->editItem(t->item(2, 1)); QApplication::processEvents();
    auto activeEditor = [t]() -> QWidget* {
        for (auto* candidate : t->findChildren<QWidget*>("mealyCellEditor"))
            if (candidate->isVisible()) return candidate;
        return nullptr;
    };
    auto* editor = activeEditor();
    require(editor, "Mealy cell opens two-field editor");
    auto* stateEdit = editor->findChild<QLineEdit*>("destinationEditor");
    auto* outputEdit = editor->findChild<QLineEdit*>("outputsEditor");
    require(stateEdit && outputEdit && !stateEdit->validator() && !outputEdit->validator(), "neither Mealy field has a validator");
    require(stateEdit->toolTip() == "Пример ввода: «a0», «a2», «-»" && outputEdit->toolTip().startsWith("Пример ввода: "),
        "both fields of the Mealy editor use example tooltips");
    stateEdit->setText(""); outputEdit->setText(" ");
    QTest::keyClick(outputEdit, Qt::Key_Return); QApplication::processEvents();
    require(t->item(2, 1)->text() == "-/-", "empty Mealy fields become dash/dash");
    t->editItem(t->item(2, 1)); QApplication::processEvents();
    editor = activeEditor(); require(editor, "Mealy editor reopens");
    stateEdit = editor->findChild<QLineEdit*>("destinationEditor");
    outputEdit = editor->findChild<QLineEdit*>("outputsEditor");
    stateEdit->setText("a0, a1"); outputEdit->setText("y4");
    QTest::keyClick(outputEdit, Qt::Key_Return); QApplication::processEvents();
    require(t->item(2, 1)->text() == "a0, a1/y4", "both raw Mealy fields commit without filtering");
    target->findChild<QPushButton*>("acceptTableButton")->click();
    require(!target->toJson().value("tableAccepted").toBool(), "multiple destination states rejected on Accept");
    t->item(2, 1)->setText("-/y4");
    target->findChild<QPushButton*>("acceptTableButton")->click();
    require(!target->toJson().value("tableAccepted").toBool(), "outputs without a destination are rejected");
    t->item(2, 1)->setText("a0/y4,@");
    target->findChild<QPushButton*>("acceptTableButton")->click();
    require(!target->toJson().value("tableAccepted").toBool(), "invalid output symbols are rejected on Accept");
    t->editItem(t->item(2, 1)); QApplication::processEvents();
    editor = activeEditor();
    require(editor, "a new composite editor opens");
    stateEdit = editor->findChild<QLineEdit*>("destinationEditor");
    outputEdit = editor->findChild<QLineEdit*>("outputsEditor");
    stateEdit->setText("a0"); outputEdit->setText("y4");
    outputEdit->setFocus();
    if (!screenshot.isEmpty()) {
        QApplication::processEvents(); window.grab().save(screenshot + ".mealy-editor.png");
    }
    // Clicking Accept must commit the active composite editor before checking it.

    target->findChild<QPushButton*>("acceptTableButton")->click();
    require(target->toJson().value("tableAccepted").toBool(), "Mealy table accepted");
    require(target->findChild<QTableWidget*>("transitionMatrix")->rowCount() == 0, "Mealy matrix also waits for a dimension");
    target->findChild<QSpinBox*>("matrixDimensionEdit")->setValue(1);
    target->findChild<QPushButton*>("configureMatrixButton")->click();
    require(hoverHelp(target->findChild<QTableWidget*>("transitionMatrix"), 0, 0).contains("x1 / y1, y2; x2 / -"),
        "Mealy matrix shows semicolon-separated edge examples");
    target->findChild<QTableWidget*>("transitionMatrix")->item(0, 0)->setText("x9/y4");
    target->findChild<QPushButton*>("acceptMatrixButton")->click();
    auto* g = target->findChild<AutomatonGraphEditor*>(); g->createVertex();
    auto gd = g->toJson(); gd.insert("edges", QJsonArray{QJsonObject{{"from", 1}, {"to", 1}, {"label", "x9/y4"}}});
    require(g->fromJson(gd, &error), "Mealy graph restores");
    target->findChild<QPushButton*>("acceptGraphButton")->click();
    require(target->completed() && workflow->isTabEnabled(3), "six accepted representations unlock report");
    const auto acceptedSource = source->acceptedAutomaton().toJson();
    const auto acceptedTarget = target->acceptedAutomaton().toJson();
    const auto hintState = source->toJson().value("hintExtents");
    auto* settingsMenu = window.findChild<QMenu*>("settingsMenu");
    auto* english = window.findChild<QAction*>("languageEnglishAction");
    auto* russian = window.findChild<QAction*>("languageRussianAction");
    require(settingsMenu && english && russian, "Settings exposes language actions");
    require(MainWindowTestAccess::save(window, temporary.filePath("accepted-work.m2ms")), "completed work saves before language switch");
    window.findChild<QAction*>("eventLogAction")->trigger(); QApplication::processEvents();
    auto* log = window.findChild<LogWindow*>("eventLogWindow");
    require(log && log->windowTitle() == "Журнал событий", "Settings opens translated event log");
    english->trigger(); QApplication::processEvents();
    require(window.findChild<QPushButton*>("continueWorkButton")->text() == "Accept" &&
        window.findChild<QPushButton*>("previousStepButton")->text() == "← Back" &&
        window.findChild<QPushButton*>("saveStepButton")->text() == "Save" &&
        window.findChild<QPushButton*>("nextStepButton")->text() == "Next →" &&
        qobject_cast<QGroupBox*>(window.findChild<HintSplitter*>("startAssignment")->widget(1))->title() == "Work instructions" &&
        window.findChild<QLabel*>("archiveSummary")->text().contains("variants: 2"),
        "new start and archive texts follow a live language switch");
    require(hoverHelp(target->findChild<QTableWidget*>("graphReference"), 2, 1) == "Not editable",
        "cell hints remain input examples after a live language switch");
    require(!MainWindowTestAccess::dirty(window) && window.windowTitle() == "M2MConvertor - accepted-work.m2ms",
        "translated generated table headings do not mark the title modified");
    if (!screenshot.isEmpty()) {
        window.grab().save(screenshot + ".english.png");
        log->grab().save(screenshot + ".log-english.png");
    }
    require(settingsMenu->title() == "Settings" && workflow->tabText(1) == "Moore automaton" &&
        source->findChild<QTabWidget*>()->tabText(0) == "Table" && table->item(0, 0)->text() == "Input signals",
        "live translation covers menus, workflow tabs and generated headers");
    require(assignmentInstructions->text().contains("Latin letters (the English alphabet)") &&
        target->findChild<QLabel*>("tableInstructions")->text().contains("a1 / y0,y2") &&
        target->findChild<QLabel*>("matrixInstructions")->text().contains("Separate labels with a semicolon") &&
        target->findChild<QLabel*>("graphInstructions")->text().contains("enter its input and outputs"),
        "explanations and instructions translate without changing automaton kind");
    require(source->completed() && target->completed() && acceptedSource == source->acceptedAutomaton().toJson() &&
        acceptedTarget == target->acceptedAutomaton().toJson() && hintState == source->toJson().value("hintExtents"),
        "language switch preserves answers, acceptance and divider sizes");
    require(table->item(4, 0)->text() == "x9" && table->item(3, 1)->text() == "a0", "user symbols and state names are never translated");
    auto* logText = log->findChild<QPlainTextEdit*>("logTextEdit");
    require(log->windowTitle() == "Application Log" && logText->toPlainText().contains("reaction from a0") &&
        logText->toPlainText().contains("Moore — Table") && !logText->toPlainText().contains("Верно."),
        "event history including formatted validation messages is retranslated");
    require(MainWindowTestAccess::html(window).contains("<html lang='en'>"), "HTML report follows selected language");
    QApplication::processEvents();
    require(window.windowTitle() == "M2MConvertor - accepted-work.m2ms*", "report input marks the title modified");
    require(QSettings().value("language").toString() == "en", "language preference is saved");
    require(!TranslationManager::instance().setLocale("fr", false).ok() && settingsMenu->title() == "Settings", "unsupported locale leaves active translation intact");
    russian->trigger(); QApplication::processEvents();
    require(settingsMenu->title() == "Настройки" && log->windowTitle() == "Журнал событий", "Russian can be restored live");
    for (auto* button : log->findChildren<QAbstractButton*>())
        require(button->width() >= button->minimumSizeHint().width(), "translated log controls retain enough space for their captions");
    if (!screenshot.isEmpty()) log->grab().save(screenshot + ".log-russian.png");
    log->hide(); window.activateWindow();
    require(workflow->widget(3)->findChildren<QLineEdit*>().size() == 4,
        "report has only names, group and record book");
    workflow->setCurrentIndex(3);
    if (!screenshot.isEmpty()) {
        QApplication::processEvents(); window.grab().save(screenshot + ".report.png");
    }
    const auto html = MainWindowTestAccess::html(window);
    require(!html.contains("Идентификатор") && !html.contains("%11") &&
        html.contains("Преподаватель &lt;&amp;&gt;") && html.contains("data:image/png;base64,"),
        "HTML report omits identifiers and keeps escaped names and embedded image");
    for (const auto& size : {QSize(1100, 820), window.minimumSizeHint(), QSize(640, 480), QSize(480, 360), QSize(900, 650)}) {
        window.resize(size); QApplication::processEvents();
        for (int editor = 0; editor < 2; ++editor) {
            workflow->setCurrentIndex(editor + 1);
            auto* representation = (editor == 0 ? source : target)->findChild<QTabWidget*>();
            for (int tab = 0; tab < 3; ++tab) {
                representation->setCurrentIndex(tab); QApplication::processEvents(); QApplication::processEvents();
                for (const auto* name : {"previousStepButton", "saveStepButton", "nextStepButton"})
                    requireVisibleAction(&window, window.findChild<QPushButton*>(name));
                auto* active = representation->currentWidget();
                if (tab == 1) requireMatrixHeadersFit(editor == 0 ? source : target);
                require(active->rect().contains(active->findChild<HintSplitter*>()->geometry()), "splitter stays inside page on shrink");
                const QStringList names = tab == 0 ?
                    QStringList{"clearTableButton", "changeTableCountsButton", "acceptTableButton"} : tab == 1 ?
                    QStringList{"clearMatrixButton", "configureMatrixButton", "acceptMatrixButton"} :
                    QStringList{"createVertexButton", "deleteVertexButton", "acceptGraphButton"};
                for (const auto& name : names) requireVisibleAction(&window, active->findChild<QPushButton*>(name));
                if (tab == 0) {
                    auto* clearTable = active->findChild<QPushButton*>("clearTableButton");
                    auto* change = active->findChild<QPushButton*>("changeTableCountsButton");
                    require(change->mapTo(active, QPoint()).x() < clearTable->mapTo(active, QPoint()).x() &&
                        change->mapTo(active, QPoint()).y() == clearTable->mapTo(active, QPoint()).y(),
                        "Change counts stays left and Clear stays right above the table");
                    require(active->findChild<QWidget*>("tableCountSetup")->isHidden(),
                        "accepted quantities and their tall button stay hidden in table mode");
                } else if (tab == 2) {
                    auto* add = active->findChild<QPushButton*>("createVertexButton");
                    auto* remove = active->findChild<QPushButton*>("deleteVertexButton");
                    const auto first = add->mapTo(active, add->rect().center());
                    const auto second = remove->mapTo(active, remove->rect().center());
                    require(first.x() < second.x() && first.y() == second.y(),
                        "graph controls stay on one row when the window shrinks");
                }
                auto* workFrame = qobject_cast<QGroupBox*>(active->findChild<HintSplitter*>()->widget(1));
                require(workFrame && workFrame->title() == "Рабочая область" &&
                    workFrame->isAncestorOf(active->findChild<QPushButton*>(names.last())),
                    "work frame contains the editor and its pinned acceptance button");
                if (auto* scroll = active->findChild<WorkScrollArea*>()) {
                    scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum());
                    QApplication::processEvents();
                    for (const auto& name : names) requireVisibleAction(&window, active->findChild<QPushButton*>(name));
                }
                for (auto* label : active->findChildren<QLabel*>()) {
                    if (label->objectName() == "graphInstructions")
                        require(label->height() >= label->heightForWidth(label->width()) - 1, "wrapped instructions keep enough height");
                }
            }
        }
        workflow->setCurrentIndex(0); QApplication::processEvents();
        requireVisibleAction(&window, window.findChild<QPushButton*>("continueWorkButton"));
        workflow->setCurrentIndex(3); QApplication::processEvents();
        requireVisibleAction(&window, window.findChild<QPushButton*>("createReportButton"));
    }
    workflow->setCurrentIndex(1); source->findChild<QTabWidget*>()->setCurrentIndex(2); QApplication::processEvents();
    if (!screenshot.isEmpty()) window.grab().save(screenshot + ".small-graph.png");
    MainWindow restored;
    require(MainWindowTestAccess::restore(restored, MainWindowTestAccess::progress(window)), "progress reloads");
    require(restored.findChild<AutomatonEditor*>("sourceEditor")->completed() &&
        restored.findChild<AutomatonEditor*>("targetEditor")->completed(), "new table and flexible graph revalidate after reload");
    require(!restored.findChild<AutomatonEditor*>("sourceEditor")->findChild<HintSplitter*>("graphHint")->expanded(),
        "hint visibility is preserved with the work");
    auto legacyWork = MainWindowTestAccess::progress(window);
    legacyWork.remove("introCompleted");
    legacyWork.insert("countsAccepted", true);
    legacyWork.insert("stateCount", 1); legacyWork.insert("inputCount", 1); legacyWork.insert("outputCount", 1);
    auto legacySource = legacyWork.value("source").toObject(); legacySource.remove("mooreSetup");
    legacyWork.insert("source", legacySource);
    {
        MainWindow migrated;
        require(MainWindowTestAccess::restore(migrated, legacyWork), "old start-page counts migrate into Moore setup");
        auto* editor = migrated.findChild<AutomatonEditor*>("sourceEditor");
        require(editor->completed() && editor->findChild<QSpinBox*>("mooreStateCount")->value() == 1 &&
            migrated.findChild<QTabWidget*>("workflowTabs")->isTabEnabled(2),
            "legacy counts and accepted answers survive the new workflow");
    }
    auto legacy = source->toJson(); legacy.remove("tableLayout"); legacy.remove("mooreSetup");
    legacy.insert("tableInputs", QJsonArray{"x9"});
    legacy.insert("table", QJsonArray{QJsonArray{"y4"}, QJsonArray{"a0"}});
    auto* restoredSource = restored.findChild<AutomatonEditor*>("sourceEditor");
    restoredSource->fromJson(legacy);
    require(restoredSource->completed() &&
        restoredSource->findChild<QTableWidget*>("transitionTable")->item(4, 0)->text() == "x9",
        "version 2 drafts migrate and are rechecked");
    auto legacyTarget = target->toJson();
    legacyTarget.remove("mealySetup");
    legacyTarget.insert("matrixDimension", "1");
    auto* restoredTarget = restored.findChild<AutomatonEditor*>("targetEditor");
    restoredTarget->fromJson(legacyTarget);
    require(restoredTarget->completed() && restoredTarget->findChild<QSpinBox*>("mealyStateCount")->value() == 1 &&
        restoredTarget->findChild<QSpinBox*>("matrixDimensionEdit")->value() == 1,
        "old Mealy work restores its table and string matrix dimension");

    source->selectStage(0);
    auto* changeCounts = source->findChild<QPushButton*>("changeTableCountsButton");
    changeCounts->click();
    {
        MainWindow draft;
        require(MainWindowTestAccess::restore(draft, MainWindowTestAccess::progress(window)) &&
            draft.findChild<AutomatonEditor*>("sourceEditor")->completed() &&
            draft.findChild<AutomatonEditor*>("targetEditor")->completed(),
            "saving in the count form with unchanged numbers preserves downstream work");
    }
    auto* countEdit = sourceStates->findChild<QLineEdit*>();
    countEdit->setFocus();
    countEdit->selectAll();
    QTest::keyClicks(countEdit, "2");
    require(source->completed(), "typing a new count leaves later data intact until commit");
    dialogs->stepChoices.append(QMessageBox::Cancel);
    QTest::keyClick(countEdit, Qt::Key_Return);
    require(dialogs->stepChoices.isEmpty() && sourceStates->value() == 1 && countEdit->text() == "1",
        "cancelling a count change restores the previous value in the editor");
    source->findChild<QPushButton*>("configureTableButton")->click();
    require(source->completed() && target->completed(),
        "opening the count form and accepting the same numbers keeps all later work");
    dialogs->stepChoices.append(QMessageBox::Cancel);
    source->findChild<QPushButton*>("clearTableButton")->click();
    require(table->item(4, 0)->text() == "x9" && target->completed(), "Cancel preserves the table and later work");

    workflow->setCurrentIndex(2);
    target->selectStage(2);
    QApplication::processEvents();
    const auto graphBefore = g->toJson();
    const auto targetMatrixBefore = target->toJson().value("matrix");
    const auto reportBefore = MainWindowTestAccess::progress(window).value("report");
    g->centerOn(g->vertices()[0].position);
    const QPoint vertexPoint = g->mapFromScene(g->vertices()[0].position);
    const QPoint draggedPoint = vertexPoint + QPoint(100, 40);
    const auto dragVertex = [&] {
        QTest::mousePress(g->viewport(), Qt::LeftButton, Qt::NoModifier, vertexPoint);
        QTest::mouseMove(g->viewport(), draggedPoint);
        QTest::mouseRelease(g->viewport(), Qt::LeftButton, Qt::NoModifier, draggedPoint);
    };
    dialogs->stepChoices.append(QMessageBox::Cancel);
    dragVertex();
    require(dialogs->stepChoices.isEmpty() && g->toJson() == graphBefore && target->completed() &&
        MainWindowTestAccess::progress(window).value("report") == reportBefore,
        "cancelling a graph drag restores the drawing and report data");
    dialogs->stepChoices.append(QMessageBox::Yes);
    dragVertex();
    require(dialogs->stepChoices.isEmpty() && g->toJson() != graphBefore && source->completed() &&
        target->toJson().value("matrix") == targetMatrixBefore && !workflow->isTabEnabled(3),
        "confirming a graph drag preserves earlier stages and disables the cleared report");
    for (auto* field : workflow->widget(3)->findChildren<QLineEdit*>())
        require(field->text().isEmpty(), "confirming a graph edit clears every report field");
    target->findChild<QPushButton*>("acceptGraphButton")->click();
    require(target->completed(), "the moved graph can be accepted again");
    MainWindowTestAccess::html(window);

    target->selectStage(0);
    const auto editMealyOutput = [&](QMessageBox::StandardButton choice) {
        t->editItem(t->item(2, 1));
        QApplication::processEvents();
        auto* field = activeEditor();
        require(field, "reopen the completed Mealy cell");
        auto* output = field->findChild<QLineEdit*>("outputsEditor");
        output->setText("y5");
        dialogs->stepChoices.append(choice);
        QTest::keyClick(output, Qt::Key_Return);
        QApplication::processEvents();
        require(dialogs->stepChoices.isEmpty(), "committing a Mealy cell invokes one step warning");
    };
    editMealyOutput(QMessageBox::Cancel);
    require(t->item(2, 1)->text() == "a0/y4" && target->completed() &&
        MainWindowTestAccess::progress(window).value("report") == reportBefore,
        "cancelling a cell edit keeps both the old value and later work");
    editMealyOutput(QMessageBox::Yes);
    require(t->item(2, 1)->text() == "a0/y5" && source->completed() && !target->completed() &&
        g->vertices().isEmpty() && target->toJson().value("matrixDimension").toInt() == 0,
        "confirming a target table edit clears its matrix and graph while preserving the source");

    workflow->setCurrentIndex(1);
    source->selectStage(2);
    dialogs->stepChoices.append(QMessageBox::Yes);
    for (int i = 0; i < 20; ++i) graph->createVertex();
    require(graph->vertices().size() == 10 && !target->hasInput() && !workflow->isTabEnabled(2),
        "the first graph edit clears the unaccepted target draft, then editing continues without another warning");
    source->findChild<QPushButton*>("deleteVertexButton")->click();
    require(graph->vertices().size() == 9 && graph->vertices().last().label.startsWith("a8"), "button deletes last vertex");
    graph->createVertex(); require(graph->vertices().last().label == "a9 / -", "last state name is reused");
    source->selectStage(1);
    dialogs->stepChoices.append(QMessageBox::Cancel);
    clear->click();
    require(dialogs->stepChoices.isEmpty() && matrix->item(0, 0)->text() == "x9" &&
        graph->vertices().size() == 10, "cancelling Clear Matrix preserves the matrix and graph");
    dialogs->stepChoices.append(QMessageBox::Cancel);
    dimension->setValue(2);
    require(dimension->value() == 1 && graph->vertices().size() == 10,
        "cancelling a dimension edit restores the old number and leaves the graph draft");
    dialogs->stepChoices.append(QMessageBox::Yes);
    dimension->setValue(2);
    require(dimension->value() == 2 && graph->vertices().isEmpty() &&
        source->toJson().value("tableAccepted").toBool() && outputs->item(0, 1)->text() == "y4",
        "changing dimensions clears the later graph and preserves the table and current matrix cells");
    source->selectStage(0);
    dialogs->stepChoices.append(QMessageBox::Yes);
    table->item(1, 1)->setText("y5");
    source->findChild<QPushButton*>("acceptTableButton")->click();
    require(dialogs->stepChoices.isEmpty() && !source->toJson().value("tableAccepted").toBool() &&
        table->item(4, 0)->text() == "x9" && matrix->rowCount() == 0 && outputs->rowCount() == 0 &&
        dimension->value() == 0 && !workflow->isTabEnabled(2),
        "changing a Moore table cell keeps its other answers and clears all later matrix data");
    const auto editedPath = temporary.filePath("edited-work.m2ms");
    QJsonObject edited;
    require(MainWindowTestAccess::save(window, editedPath) && ProgressStore::read(editedPath, &edited).ok(),
        "write the edited work after clearing its later steps");
    MainWindow reopened;
    require(MainWindowTestAccess::restore(reopened, edited, editedPath), "restore the edited work");
    const auto* reopenedSource = reopened.findChild<AutomatonEditor*>("sourceEditor");
    const auto* reopenedOutput = reopenedSource->findChild<QTableWidget*>("transitionTable")->item(1, 1);
    require(reopenedOutput && reopenedOutput->text() == "y5" &&
        reopenedSource->findChild<QTableWidget*>("transitionMatrix")->rowCount() == 0 &&
        !reopened.findChild<AutomatonEditor*>("targetEditor")->hasInput() &&
        !reopened.findChild<QTabWidget*>("workflowTabs")->isTabEnabled(3),
        "reopening the cleared work preserves the edit and leaves later steps empty");
}

void testVariantStepChange() {
    QTemporaryDir temporary;
    const auto task = terminalMooreVariant();
    auto second = task;
    ++second.number;
    const auto databasePath = temporary.filePath("variants.db");
    makeVariantDatabase(databasePath, {task, second});
    MainWindow window;
    require(MainWindowTestAccess::open(window, databasePath), "open two variants of the same direction");
    MainWindowTestAccess::begin(window);
    MainWindowTestAccess::acceptCounts(window);
    const auto source = window.findChild<AutomatonEditor*>("sourceEditor");
    auto* table = source->findChild<QTableWidget*>("transitionTable");
    table->item(4, 0)->setText("x1");
    const auto path = temporary.filePath("first.m2ms");
    require(MainWindowTestAccess::save(window, path), "save the first variant with a table draft");

    auto* workflow = window.findChild<QTabWidget*>("workflowTabs");
    workflow->setCurrentIndex(0);
    auto* variantNumber = window.findChild<QSpinBox*>("variantNumber");
    auto* acceptVariant = window.findChild<QPushButton*>("continueWorkButton");
    variantNumber->setValue(second.number);
    dialogs->stepChoices.append(QMessageBox::Cancel);
    acceptVariant->click();
    require(dialogs->stepChoices.isEmpty() && dialogs->stepWarnings.last().contains("данные всех последующих этапов") &&
        variantNumber->value() == task.number &&
        workflow->isTabEnabled(1) && table->item(4, 0)->text() == "x1",
        "cancelling a variant change restores access to the first variant's draft");

    variantNumber->setValue(second.number);
    dialogs->stepChoices.append(QMessageBox::Yes);
    acceptVariant->click();
    QJsonObject saved;
    require(dialogs->stepChoices.isEmpty() && variantNumber->value() == second.number && !source->hasInput() &&
        ProgressStore::read(path, &saved).ok() && saved.value("variantNumber").toInt() == task.number &&
        saved.value("source").toObject().value("table").toArray()[4].toArray()[0].toString() == "x1",
        "confirming a variant change clears the active draft while the previous saved file remains available");
}

void testJournal() {
    auto& logger = Logger::instance(); logger.clear();
    const auto error = Result::error(Message(QT_TRANSLATE_NOOP("Result", "Такт %1: не задан вход %2.")).arg(4, QString("x9")), ResultCategory::Validation)
        .withContext(Message("expected y7")).withDetails("actual y8");
    logger.log(Result::success(Message(QT_TRANSLATE_NOOP("Result", "Приложение запущено."))));
    logger.log(Result::warning(Message(QT_TRANSLATE_NOOP("Result", "В BazaVar нет вариантов.")), ResultCategory::Archive));
    static QStringList console;
    console.clear();
    auto handler = qInstallMessageHandler([](QtMsgType, const QMessageLogContext&, const QString& text) { console.append(text); });
    logger.log(error);
    qInstallMessageHandler(handler);
    LogWindow journal; journal.show(); QApplication::processEvents();
    auto* text = journal.findChild<QPlainTextEdit*>("logTextEdit");
    const auto hidden = [](const QString& text) {
        return !text.contains("Такт 4") && !text.contains("Step 4") && !text.contains("x9") &&
            !text.contains("y7") && !text.contains("y8");
    };
    require(logger.history().size() == 3 && text->toPlainText().contains("Данные заполнены неверно.") &&
        hidden(text->toPlainText()) && hidden(console.join('\n')) && hidden(Logger::line(error)) &&
        logger.history().last().message().text() == "Данные заполнены неверно." && logger.history().last().details().isEmpty(),
        "journal history, formatted lines and console contain no answer diagnostics");
    journal.findChild<QCheckBox*>("showInfoBox")->setChecked(false);
    require(!text->toPlainText().contains("Приложение запущено") && text->toPlainText().contains("Данные заполнены неверно."), "severity filter hides only matching events");
    journal.findChild<QPushButton*>("copyButton")->click();
    require(QApplication::clipboard()->text() == text->toPlainText(), "copy without selection copies the filtered log");
    auto cursor = text->textCursor(); cursor.movePosition(QTextCursor::Start);
    cursor.movePosition(QTextCursor::NextWord, QTextCursor::KeepAnchor);
    text->setTextCursor(cursor);
    const auto selected = cursor.selectedText();
    journal.findChild<QPushButton*>("copyButton")->click();
    require(QApplication::clipboard()->text() == selected, "copy respects selected log text");
    QTemporaryDir directory; const auto path = directory.filePath("журнал.txt");
    require(journal.saveTo(path).ok(), "log saves atomically as UTF-8");
    QFile file(path); require(file.open(QIODevice::ReadOnly) && QString::fromUtf8(file.readAll()) == text->toPlainText(), "saved log matches the visible filtered entries");
    require(!journal.saveTo(directory.filePath("missing/log.txt")).ok(), "failed log save returns an error");
    TranslationManager::instance().setLocale("en", false); QApplication::processEvents();
    require(error.text().contains("Step 4") && text->toPlainText().contains("The data is incorrect.") && hidden(text->toPlainText()),
        "switching language translates the generic feedback without restoring answer details");
    journal.findChild<QPushButton*>("clearButton")->click();
    require(logger.history().isEmpty() && text->toPlainText().isEmpty(), "clear empties history and all views");
    TranslationManager::instance().setLocale("ru_RU", false);
}

void testBoundedGraph(const QString& screenshot) {
    AutomatonGraphEditor graph;
    graph.resize(700, 480); graph.show();
    for (int i = 0; i < 3; ++i) graph.createVertex();
    auto data = graph.toJson();
    data.insert("edges", QJsonArray{
        QJsonObject{{"from", 1}, {"to", 2}, {"label", "x0/y0"}},
        QJsonObject{{"from", 2}, {"to", 3}, {"label", "x1/-"}},
        QJsonObject{{"from", 2}, {"to", 2}, {"label", "x2/y0"}}});
    require(graph.fromJson(data), "stress graph loads with incoming, outgoing and loop edges");
    QApplication::processEvents();
    const auto canvas = graph.scene()->sceneRect();
    const auto savedGraph = graph.toJson();
    const QSignalSpy graphEdits(&graph, &AutomatonGraphEditor::graphChanged);
    auto* viewport = graph.viewport();
    const QPoint cursor = viewport->rect().center() + QPoint(80, 40);
    const auto wheel = [&](int angle, int pixels, Qt::KeyboardModifiers modifiers) {
        QWheelEvent event(cursor, viewport->mapToGlobal(cursor), QPoint(0, pixels), QPoint(0, angle),
            Qt::NoButton, modifiers, Qt::NoScrollPhase, false);
        QApplication::sendEvent(viewport, &event);
    };
    const auto scale = [&] { return graph.transform().m11(); };
    const int scroll = graph.verticalScrollBar()->value();
    wheel(-120, 0, Qt::NoModifier);
    require(qFuzzyCompare(scale(), 1.0) && graph.verticalScrollBar()->value() > scroll,
        "the wheel without Ctrl still scrolls");

    const QPointF underCursor = graph.mapToScene(cursor);
    wheel(120, 0, Qt::ControlModifier);
    require(qFuzzyCompare(scale(), 1.1) && (graph.mapFromScene(underCursor) - cursor).manhattanLength() <= 2,
        "Ctrl and a wheel notch zoom in around the cursor");
    wheel(-120, 0, Qt::ControlModifier);
    require(qFuzzyCompare(scale(), 1.0), "the opposite wheel notch reverses the zoom");
    wheel(0, -12, Qt::ControlModifier);
    require(scale() < 1.0, "pixel wheel deltas can also zoom out");
    wheel(12000, 0, Qt::ControlModifier);
    require(qFuzzyCompare(scale(), 1.6), "zooming in stops at 160 percent");
    wheel(-12000, 0, Qt::ControlModifier);
    require(qFuzzyCompare(scale(), 0.6), "zooming out stops at 60 percent");
    require(graphEdits.isEmpty() && graph.toJson() == savedGraph && graph.scene()->sceneRect() == canvas,
        "zooming leaves the graph data and workspace coordinates unchanged");

    const auto initial = graph.vertices()[1].position;
    graph.centerOn(initial);
    const auto start = graph.mapFromScene(initial);
    QTest::mousePress(graph.viewport(), Qt::LeftButton, Qt::NoModifier, start);
    for (int i = 0; i < 160; ++i) {
        const QPointF point((i & 1) ? -100000 : 100000, (i & 2) ? -100000 : 100000);
        QMouseEvent move(QEvent::MouseMove, point, graph.viewport()->mapToGlobal(point.toPoint()),
            Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(graph.viewport(), &move);
        if (i % 10 == 0) QApplication::processEvents();
        require(graph.scene()->sceneRect() == canvas, "dragging never changes scene or scroll bounds");
        for (const auto& vertex : graph.vertices())
            require(AutomatonGraphEditor::workspaceRect().adjusted(34, 34, -34, -34).contains(vertex.position),
                "whole vertices stay inside the visible workspace boundary");
    }
    QMouseEvent release(QEvent::MouseButtonRelease, QPointF(start), graph.viewport()->mapToGlobal(start),
        Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(graph.viewport(), &release);
    require(QLineF(initial, graph.vertices()[1].position).length() > 300 && graph.edges().size() == 3,
        "far dragging moves the vertex to a boundary while retaining all attached edges");
    // Also exercise programmatic restores and moves beyond the old, unbounded scene.
    auto legacy = graph.toJson();
    auto vertices = legacy.value("vertices").toArray();
    auto first = vertices[0].toObject(); first.insert("x", 1e12); first.insert("y", -1e12); vertices[0] = first;
    legacy.insert("vertices", vertices);
    auto edges = legacy.value("edges").toArray();
    auto edge = edges[0].toObject(); edge.insert("controlX", -1e12); edge.insert("controlY", 1e12); edges[0] = edge;
    legacy.insert("edges", edges);
    require(graph.fromJson(legacy), "old off-canvas progress safely restores");
    for (const auto& vertex : graph.vertices())
        require(AutomatonGraphEditor::workspaceRect().contains(vertex.position), "restored positions are bounded");
    for (const auto& edge : graph.edges())
        require(qAbs(edge.controlOffset.x()) <= canvas.width() && qAbs(edge.controlOffset.y()) <= canvas.height(),
            "restored edge bends cannot grow an unbounded path");
    graph.centerOn(graph.vertices().first().position); QApplication::processEvents();
    if (!screenshot.isEmpty()) graph.grab().save(screenshot + ".canvas-boundary.png");
}

void testUnsavedChanges() {
    MainWindow window;
    TrainingVariant task; task.number = 7; task.reaction = {{"x9", {"y4"}}};
    auto start = [&] {
        require(MainWindowTestAccess::setup(window, task), "fresh work starts");
        window.findChild<QStackedWidget*>()->setCurrentIndex(1);
        window.show(); window.activateWindow(); QApplication::processEvents();
    };
    int questions = 0;
    auto answer = [&](QMessageBox::StandardButton choice) {
        QTimer::singleShot(0, &window, [&, choice] {
            if (auto* dialog = window.findChild<QMessageBox*>("unsavedChangesDialog")) {
                ++questions;
                dialog->button(choice)->click();
            }
        });
    };
    start();
    const QString draftTitle = "M2MConvertor - variant-7.m2ms";
    const QString savedTitle = "M2MConvertor - work.m2ms";
    require(!MainWindowTestAccess::dirty(window) && window.windowTitle() == draftTitle,
        "new untouched work shows the suggested filename without an asterisk");
    answer(QMessageBox::Cancel); MainWindowTestAccess::back(window); QApplication::processEvents();
    require(questions == 0 && window.findChild<QStackedWidget*>()->currentIndex() == 0 &&
        !window.windowTitle().contains(".m2ms"), "returning from untouched work restores the landing title");
    start();
    TranslationManager::instance().setLocale("en", false); QApplication::processEvents();
    window.findChild<AutomatonEditor*>("sourceEditor")->findChild<HintSplitter*>("tableAssignment")->setExpanded(false);
    require(!MainWindowTestAccess::dirty(window) && window.windowTitle() == draftTitle,
        "language and hint layout changes do not mark answers modified");
    TranslationManager::instance().setLocale("ru_RU", false);
    MainWindowTestAccess::acceptCounts(window);
    QApplication::processEvents();
    require(window.windowTitle() == draftTitle + "*", "adding the initial table marks the draft title modified");
    QTemporaryDir temporary; const auto path = temporary.filePath("work.m2ms");
    require(MainWindowTestAccess::save(window, path) && !MainWindowTestAccess::dirty(window) &&
        window.windowTitle() == savedTitle, "successful save displays the filename and clears the asterisk");
    window.activateWindow(); QApplication::processEvents();
    auto* source = window.findChild<AutomatonEditor*>("sourceEditor");
    source->findChild<QPushButton*>("changeTableCountsButton")->click();
    QApplication::processEvents();
    require(window.windowTitle() == savedTitle && !MainWindowTestAccess::dirty(window),
        "opening the count form with saved counts keeps the title clean");
    source->findChild<QPushButton*>("configureTableButton")->click();
    window.activateWindow(); QApplication::processEvents();
    auto* table = source->findChild<QTableWidget*>("transitionTable");
    table->editItem(table->item(4, 0)); QApplication::processEvents();
    auto* edit = table->findChild<QLineEdit*>(); require(edit, "pending cell editor opens");
    edit->setText("x8"); edit->setFocus();
    const QKeySequence saveKeys(QKeySequence::Save);
    QTest::keyClick(edit, saveKeys[0].key(), saveKeys[0].keyboardModifiers());
    QApplication::processEvents();
    QJsonObject quickSaved;
    require(ProgressStore::read(path, &quickSaved).ok() && !MainWindowTestAccess::dirty(window) &&
        quickSaved.value("source").toObject().value("table").toArray()[4].toArray()[0].toString() == "x8",
        "Save shortcut commits the active editor and writes the existing work file");
    table->item(4, 0)->setText("x7");
    QApplication::processEvents();
    require(window.windowTitle() == savedTitle + "*", "editing the saved table adds an asterisk");
    table->item(4, 0)->setText("x8");
    QApplication::processEvents();
    require(window.windowTitle() == savedTitle, "restoring the saved value clears the asterisk");
    table->editItem(table->item(4, 0)); QApplication::processEvents();
    edit = nullptr;
    for (auto* candidate : table->findChildren<QLineEdit*>())
        if (candidate->isVisible()) { edit = candidate; break; }
    require(edit, "cell editor reopens after quick save");
    edit->setText("x9"); edit->setFocus();
    answer(QMessageBox::Cancel); require(!window.close(), "Cancel prevents closing dirty work"); QApplication::processEvents();
    require(questions == 1 && table->item(4, 0)->text() == "x9" && MainWindowTestAccess::dirty(window) &&
        window.windowTitle() == savedTitle + "*",
        "closing commits the active cell before checking unsaved changes");
    answer(QMessageBox::Cancel); MainWindowTestAccess::back(window); QApplication::processEvents();
    require(questions == 2 && window.findChild<QStackedWidget*>()->currentIndex() == 1,
        "Cancel also prevents returning to variant selection");
    answer(QMessageBox::Save); require(window.close(), "Save writes work before closing"); QApplication::processEvents();
    QJsonObject saved; require(ProgressStore::read(path, &saved).ok() && !MainWindowTestAccess::dirty(window), "saved work is clean");
    require(saved.value("source").toObject().value("table").toArray()[4].toArray()[0].toString() == "x9",
        "the pending cell is present in the saved file");
    window.show(); QApplication::processEvents();
    answer(QMessageBox::Cancel); MainWindowTestAccess::back(window); QApplication::processEvents();
    require(questions == 3 && window.findChild<QStackedWidget*>()->currentIndex() == 0,
        "saved work returns without an extra warning");
    start(); MainWindowTestAccess::acceptCounts(window);
    require(!MainWindowTestAccess::save(window, temporary.filePath("missing/work.m2ms")), "unwritable destination returns failure");
    answer(QMessageBox::Save); require(!window.close(), "save failure prevents closing"); QApplication::processEvents();
    require(MainWindowTestAccess::dirty(window) && window.windowTitle().endsWith('*'),
        "failed save retains the unsaved state and asterisk");
    answer(QMessageBox::Discard); MainWindowTestAccess::back(window); QApplication::processEvents();
    require(window.findChild<QStackedWidget*>()->currentIndex() == 0, "Discard returns to selection");
    start(); MainWindowTestAccess::acceptCounts(window);
    answer(QMessageBox::Discard); require(window.close(), "Discard allows closing dirty work"); QApplication::processEvents();
}

void testHintDrag() {
    auto* hint = new TaskImage;
    auto* work = new QWidget; work->setMinimumHeight(90);
    HintSplitter splitter("Подсказка", hint, work, "testDivider");
    splitter.resize(600, 500); splitter.show(); QApplication::processEvents();
    auto* handle = splitter.handle(1);
    require(handle->toolTip() == "Потяните за границу, что бы изменить размер области",
        "divider tooltip uses the requested short wording");
    const int stop = splitter.widget(0)->minimumHeight();
    auto moveTo = [&](int y) {
        const auto global = splitter.mapToGlobal(QPoint(splitter.width() / 2, y + splitter.handleWidth() / 2));
        QTest::mouseMove(handle, handle->mapFromGlobal(global), 20);
    };
    QTest::mousePress(handle, Qt::LeftButton, Qt::NoModifier, handle->rect().center());
    moveTo(stop);
    require(splitter.hintExtent() >= stop, "hint reaches its minimum stop before collapsing");
    moveTo(0);
    QTest::mouseRelease(handle, Qt::LeftButton, Qt::NoModifier, handle->rect().center());
    require(splitter.hintExtent() == 0 && handle->height() == splitter.handleWidth(), "continued drag collapses hint to the narrow divider");
    QTest::mousePress(handle, Qt::LeftButton, Qt::NoModifier, handle->rect().center());
    moveTo(180);
    QTest::mouseRelease(handle, Qt::LeftButton, Qt::NoModifier, handle->rect().center());
    require(splitter.expanded(), "dragging the remaining handle reopens the hint");
    QTest::mouseDClick(handle, Qt::LeftButton); require(!splitter.expanded(), "double click can collapse hint");
    QTest::keyClick(handle, Qt::Key_Return); require(splitter.expanded(), "keyboard can restore hint");
}

void testMenuColorsAndDividerGaps() {
    QMenuBar menu;
    menu.setNativeMenuBar(false);
    AppIcons::configureMenuBar(&menu);
    auto* file = menu.addMenu(AppIcons::icon(AppIcons::Kind::File), "File");
    menu.resize(320, 40); menu.show();
    for (const auto& text : {QColor(15, 85, 140), QColor(220, 235, 190)}) {
        auto colors = menu.palette();
        colors.setColor(QPalette::WindowText, text);
        colors.setColor(QPalette::ButtonText, QColor(175, 35, 90));
        menu.setPalette(colors); QApplication::processEvents();
        const auto image = menu.grab().toImage();
        auto caption = menu.actionGeometry(file->menuAction()).adjusted(26, 0, 0, 0);
        const auto area = QRect(qRound(caption.x() * image.devicePixelRatio()), qRound(caption.y() * image.devicePixelRatio()),
            qRound(caption.width() * image.devicePixelRatio()), qRound(caption.height() * image.devicePixelRatio())).intersected(image.rect());
        int matching = 0;
        for (int y = area.top(); y <= area.bottom(); ++y)
            for (int x = area.left(); x <= area.right(); ++x) {
                const auto pixel = image.pixelColor(x, y);
                if (qAbs(pixel.red() - text.red()) < 18 && qAbs(pixel.green() - text.green()) < 18 && qAbs(pixel.blue() - text.blue()) < 18)
                    ++matching;
            }
        require(matching > 4, "menu captions repaint using the current WindowText color");
    }
    for (const auto orientation : {Qt::Vertical, Qt::Horizontal}) {
        for (const auto& background : {QColor(42, 44, 47), QColor(245, 245, 245)}) {
            QWidget page; page.setAutoFillBackground(true);
            auto palette = page.palette(); palette.setColor(QPalette::Window, background);
            palette.setColor(QPalette::WindowText, background.lightness() > 128 ? Qt::black : Qt::white);
            page.setPalette(palette);
            auto* layout = new QVBoxLayout(&page);
            auto* split = new HintSplitter("Hint", new QWidget, new QWidget, "gapTest", orientation);
            layout->addWidget(split); page.resize(600, 400); page.show(); QApplication::processEvents();
            auto* handle = split->handle(1);
            const auto image = handle->grab().toImage();
            auto pixel = [&](QPoint point) {
                return image.pixelColor(qFloor((point.x() + 0.5) * image.devicePixelRatio()),
                    qFloor((point.y() + 0.5) * image.devicePixelRatio()));
            };
            const auto before = orientation == Qt::Vertical ? QPoint(60, 2) : QPoint(2, 60);
            const auto after = orientation == Qt::Vertical ? QPoint(60, handle->height() - 3) : QPoint(handle->width() - 3, 60);
            const auto track = orientation == Qt::Vertical ? QPoint(60, handle->rect().center().y()) : QPoint(handle->rect().center().x(), 60);
            require(pixel(before) == background && pixel(after) == background, "divider leaves genuine page-colored gaps on both sides");
            // A one-pixel line can land between logical pixels at fractional DPI.
            const int tx = qRound(track.x() * image.devicePixelRatio());
            const int ty = qRound(track.y() * image.devicePixelRatio());
            bool visibleTrack = false;
            for (int offset = -2; offset <= 2; ++offset) {
                const auto point = orientation == Qt::Vertical ? QPoint(tx, ty + offset) : QPoint(tx + offset, ty);
                if (image.rect().contains(point)) visibleTrack |= image.pixelColor(point) != background;
            }
            require(visibleTrack, "thin divider remains visible between the gaps");
        }
    }
}

void testImages() {
    QImage source(1200, 300, QImage::Format_RGB32); source.fill(Qt::red);
    QByteArray bytes; QBuffer buffer(&bytes); buffer.open(QIODevice::WriteOnly); source.save(&buffer, "PNG");
    TaskImage image; image.setImageData(bytes); image.show();
    for (const auto& size : {QSize(301, 180), QSize(901, 90), QSize(101, 500)}) {
        image.resize(size); QApplication::processEvents();
        const auto fit = image.imageRect();
        require(image.contentsRect().contains(fit), "image always fits the available viewport");
        require(qAbs(double(fit.width()) / fit.height() - 4.0) < 0.2, "image keeps original aspect ratio");
        const auto rendered = image.grab().toImage();
        require(rendered.pixelColor(QPoint(qRound(fit.center().x() * rendered.devicePixelRatio()),
                                          qRound(fit.center().y() * rendered.devicePixelRatio()))).red() > 200, "fitted image is rendered");
    }
}

void testValidationAndFeedback() {
    MainWindow window;
    require(!window.findChild<QWidget*>("notificationArea"), "result messages no longer use a footer");
    MainWindowTestAccess::notify(window, Result::success(Message("Saved")));
    require(lastPopupText() == "Saved" && dialogs->icons.last() == QMessageBox::Information,
        "successful actions open information dialogs");
    MainWindowTestAccess::notify(window, Result::error(Message("Wrong counts"), ResultCategory::Validation).withDetails("Expected 7"));
    require(lastPopupText() == "Данные заполнены неверно." && dialogs->icons.last() == QMessageBox::Warning,
        "validation failures open generic warning dialogs without diagnostic details");
    MainWindowTestAccess::notify(window, Result::error(Message("Cannot save"), ResultCategory::Progress));
    require(dialogs->icons.last() == QMessageBox::Critical, "file failures open error dialogs");
}

int main(int argc, char** argv) {
    QApplication app(argc, argv);
    MessageDialogs recorder; dialogs = &recorder; app.installEventFilter(&recorder);
    if (argc > 1) recorder.screenshotPrefix = QString::fromLocal8Bit(argv[1]);
    app.setAttribute(Qt::AA_DontUseNativeDialogs);
    app.setStyle(new ContrastStyle);
    QTemporaryDir settings;
    QCoreApplication::setOrganizationName("M2MTests"); QCoreApplication::setApplicationName("M2MConvertorTests");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    require(TranslationManager::instance().setLocale("ru_RU", false).ok(), "Russian translation resource loads");
    QPalette dark = app.palette();
    dark.setColor(QPalette::Window, QColor(32, 34, 37));
    dark.setColor(QPalette::WindowText, Qt::white);
    dark.setColor(QPalette::Base, QColor(24, 26, 29));
    dark.setColor(QPalette::AlternateBase, QColor(42, 45, 49));
    dark.setColor(QPalette::Text, Qt::white);
    dark.setColor(QPalette::Button, QColor(48, 51, 56));
    dark.setColor(QPalette::ButtonText, Qt::white);
    app.setPalette(dark);
    MainWindow window;
    window.show();
    app.processEvents();
    require(window.screen()->availableGeometry().contains(window.frameGeometry()),
            "initial window including its frame fits the available screen");
    require(window.windowTitle().contains(QStringLiteral("M2MConvertor")),
            "application title is configured");
    require(window.styleSheet().isEmpty(), "operating-system palette is not overridden");
    auto* openArchive = window.findChild<QPushButton*>(QStringLiteral("openArchiveButton"));
    auto* begin = window.findChild<QPushButton*>(QStringLiteral("beginWorkButton"));
    auto* openProgress = window.findChild<QPushButton*>(QStringLiteral("openProgressButton"));
    require(openArchive && begin && openProgress, "landing actions are available");
    auto* mooreChoice = window.findChild<QPushButton*>("mooreToMealyButton");
    auto* mealyChoice = window.findChild<QPushButton*>("mealyToMooreButton");
    require(mooreChoice && mealyChoice && mooreChoice->isCheckable() && mealyChoice->isCheckable() &&
        !mooreChoice->isChecked() && !mealyChoice->isChecked(), "the landing screen starts without a selected conversion");
    QTest::mouseClick(begin, Qt::LeftButton); QApplication::processEvents();
    require(lastPopupText() == "Выберите тип преобразования" &&
        window.findChild<QStackedWidget*>()->currentIndex() == 0,
        "Create without a direction asks for the conversion type");
    QTest::mouseClick(mooreChoice, Qt::LeftButton);
    QTest::mouseClick(mealyChoice, Qt::LeftButton);
    require(!mooreChoice->isChecked() && mealyChoice->isChecked(), "the two conversion choices are mutually exclusive");
    require(!window.windowIcon().pixmap(32,32).isNull(), "the bundled application icon remains available");
    require(openProgress->text() == "Открыть" && begin->text() == "Создать", "landing actions use the requested short captions");
    require(begin->styleSheet().isEmpty(), "buttons keep the operating-system style");
    const auto startupSize = window.size();
    for (const auto locale : {"ru_RU", "en"}) {
        TranslationManager::instance().setLocale(locale, false);
        for (const auto& size : {QSize(900, 500), QSize(480, 360), QSize(350, 300)}) {
            window.resize(size); QApplication::processEvents(); QApplication::processEvents();
            for (auto* button : {mooreChoice, mealyChoice, begin, openProgress}) requireVisibleAction(&window, button);
            const auto a = begin->mapTo(&window, QPoint());
            const auto b = openProgress->mapTo(&window, QPoint());
            require(a.x() < b.x() && a.y() == b.y(),
                "variant card actions keep their left/right order and one baseline");
        }
    }
    TranslationManager::instance().setLocale("ru_RU", false);
    window.resize(startupSize); QApplication::processEvents(); QApplication::processEvents();
    require(mooreChoice->palette().color(QPalette::ButtonText) == Qt::white,
        "landing controls inherit the operating-system dark palette");
    require(mooreChoice->geometry().top() < mealyChoice->geometry().top() &&
        mooreChoice->geometry().width() == mealyChoice->geometry().width(),
        "conversion choices are stacked at equal widths");
    auto* workflow = window.findChild<QTabWidget*>(QStringLiteral("workflowTabs"));
    require(workflow && workflow->count() == 4, "four-stage workflow is created");
    require(workflow->tabText(0) == QString::fromUtf8("Выбор варианта"),
            "the first workflow tab is Variant selection");
    require(!workflow->isTabEnabled(1) && !workflow->isTabEnabled(2) &&
            !workflow->isTabEnabled(3), "later stages are initially locked");
    require(window.findChild<QPushButton*>(QStringLiteral("createVertexButton")) &&
            window.findChild<QPushButton*>(QStringLiteral("deleteVertexButton")),
            "graph page exposes the two requested vertex commands");

    Automaton graphTemplate;
    graphTemplate.kind = AutomatonKind::Mealy;
    graphTemplate.states = {QStringLiteral("q1"), QStringLiteral("q2")};
    graphTemplate.inputs = {QStringLiteral("x1")};
    graphTemplate.outputs = {QStringLiteral("y1")};
    graphTemplate.initialState = 0;
    graphTemplate.transitions = {{0, 0, 1, {0}}, {1, 0, 0, {0}}};
    AutomatonGraphEditor graphEditor;
    graphEditor.resize(760, 520);
    graphEditor.setTemplate(graphTemplate);
    graphEditor.show();
    app.processEvents();
    graphEditor.createVertex();
    graphEditor.createVertex();
    require(graphEditor.vertices().size() == 2 &&
            graphEditor.vertices()[0].label == QStringLiteral("a0") &&
            graphEditor.vertices()[1].label == QStringLiteral("a1"),
            "vertex command creates movable suggested states");
    const QPointF initialFirstPosition = graphEditor.vertices()[0].position;
    const QPoint firstPoint = graphEditor.mapFromScene(graphEditor.vertices()[0].position);
    const QPoint secondPoint = graphEditor.mapFromScene(graphEditor.vertices()[1].position);
    QTest::mouseClick(graphEditor.viewport(), Qt::LeftButton, Qt::NoModifier, firstPoint);
    QTest::mouseClick(graphEditor.viewport(), Qt::LeftButton, Qt::ControlModifier, secondPoint);
    require(graphEditor.edges().size() == 1,
            "Ctrl-click on a second vertex creates an edge");

    const QPoint dragTarget = firstPoint + QPoint(85, 55);
    QTest::mousePress(graphEditor.viewport(), Qt::LeftButton, Qt::NoModifier, firstPoint);
    QTest::mouseMove(graphEditor.viewport(), dragTarget, 20);
    QTest::mouseRelease(graphEditor.viewport(), Qt::LeftButton, Qt::NoModifier, dragTarget);
    require(QLineF(graphEditor.vertices()[0].position, initialFirstPosition).length() > 20,
            "vertices can be dragged and edges follow their positions");

    const QVector<GraphVertexData> movedVertices = graphEditor.vertices();
    const QPointF edgeMiddle = (movedVertices[0].position + movedVertices[1].position) / 2.0;
    const QPoint middlePoint = graphEditor.mapFromScene(edgeMiddle);
    const QPoint bendTarget = middlePoint + QPoint(0, 70);
    QTest::mousePress(graphEditor.viewport(), Qt::LeftButton, Qt::NoModifier, middlePoint);
    QTest::mouseMove(graphEditor.viewport(), bendTarget, 20);
    QTest::mouseRelease(graphEditor.viewport(), Qt::LeftButton, Qt::NoModifier, bendTarget);
    require(QLineF(QPointF(), graphEditor.edges()[0].controlOffset).length() > 20,
            "an edge can be dragged away from its automatic curve");

    AutomatonGraphEditor restoredGraph;
    restoredGraph.setTemplate(graphTemplate);
    QString graphError;
    QJsonObject savedGraph = graphEditor.toJson();
    QJsonArray savedEdges = savedGraph.value(QStringLiteral("edges")).toArray();
    QJsonObject savedEdge = savedEdges[0].toObject();
    savedEdge.insert(QStringLiteral("label"), QStringLiteral("x1 / y1"));
    savedEdges[0] = savedEdge;
    savedGraph.insert(QStringLiteral("edges"), savedEdges);
    require(restoredGraph.fromJson(savedGraph, &graphError) &&
            restoredGraph.vertices().size() == 2 && restoredGraph.edges().size() == 1 &&
            restoredGraph.edges()[0].label == QStringLiteral("x1 / y1") &&
            QLineF(QPointF(), restoredGraph.edges()[0].controlOffset).length() > 20,
            "labels, vertex positions and manual edge curves survive progress serialization");

    const QPoint movedFirstPoint = graphEditor.mapFromScene(graphEditor.vertices()[0].position);
    QTest::mouseClick(graphEditor.viewport(), Qt::LeftButton, Qt::NoModifier, movedFirstPoint);
    QTest::keyClick(graphEditor.viewport(), Qt::Key_Backspace);
    require(graphEditor.vertices().size() == 1 && graphEditor.edges().isEmpty(),
            "Backspace removes a selected vertex and its edges");

    Automaton mooreTemplate;
    mooreTemplate.kind = AutomatonKind::Moore;
    mooreTemplate.states = {QStringLiteral("s1")};
    mooreTemplate.inputs = {QStringLiteral("x1")};
    mooreTemplate.outputs = {QStringLiteral("y1")};
    mooreTemplate.initialState = 0;
    mooreTemplate.mooreOutputs = {{0}};
    mooreTemplate.transitions = {{0, 0, 0, {}}};
    AutomatonGraphEditor loopEditor;
    loopEditor.resize(500, 400);
    loopEditor.setTemplate(mooreTemplate);
    loopEditor.show();
    app.processEvents();
    loopEditor.createVertex();
    require(loopEditor.vertices()[0].label == QStringLiteral("a0 / -"),
            "Moore vertices receive state/output labels");
    const QPoint loopPoint = loopEditor.mapFromScene(loopEditor.vertices()[0].position);
    QTimer::singleShot(0, [] {
        for (auto* widget : QApplication::topLevelWidgets()) {
            if (auto* dialog = qobject_cast<QInputDialog*>(widget)) {
                auto* field = dialog->findChild<QLineEdit*>();
                require(field && !field->validator(), "graph label field has no typing validator");
                field->setText("bad @ output"); dialog->accept();
            }
        }
    });
    QTest::mouseDClick(loopEditor.viewport(), Qt::LeftButton, Qt::NoModifier, loopPoint);
    require(loopEditor.vertices()[0].label == "a0 / bad @ output", "graph labels retain raw invalid drafts");
    QTest::mouseClick(loopEditor.viewport(), Qt::LeftButton, Qt::NoModifier, loopPoint);
    QTest::mouseClick(loopEditor.viewport(), Qt::LeftButton, Qt::ControlModifier, loopPoint);
    require(loopEditor.edges().size() == 1 &&
            loopEditor.edges()[0].fromId == loopEditor.edges()[0].toId,
            "Ctrl-click on the selected vertex creates a self-loop");
    if (argc > 1) {
        require(window.grab().save(QString::fromLocal8Bit(argv[1])),
                "GUI smoke screenshot is saved");
        auto* pages = window.findChild<QStackedWidget*>();
        require(pages, "main page stack is available");
        pages->setCurrentIndex(1);
        app.processEvents();
        require(window.grab().save(QString::fromLocal8Bit(argv[1]) + QStringLiteral(".workspace.png")),
                "workspace GUI smoke screenshot is saved");
        restoredGraph.resize(760, 520);
        restoredGraph.show();
        app.processEvents();
        require(restoredGraph.grab().save(
                    QString::fromLocal8Bit(argv[1]) + QStringLiteral(".graph.png")),
                "interactive graph screenshot is saved");
    }
    testReactionWorkflow(window, argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString());
    testVariantStepChange();
    testDirectionalWorkflows();
    testOpeningDirectionalWorkFiles();
    testAutomaticDatabaseSelection();
    testDefaultWorkDirectory();
    testBoundedGraph(argc > 1 ? QString::fromLocal8Bit(argv[1]) : QString());
    testUnsavedChanges();
    testJournal();
    testHintDrag();
    testMenuColorsAndDividerGaps();
    testImages();
    testValidationAndFeedback();
    std::cout << "PASS GUI startup, workflow gates and interactive graph editor\n";
    return 0;
}
