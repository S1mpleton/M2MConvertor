#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "infrastructure/variantarchive.h"

#include <QJsonObject>
#include <QMainWindow>
#include <QTimer>
#include <optional>

class AutomatonEditor;
class QAction;
class QButtonGroup;
class QSpinBox;
class QLabel;
class TaskImage;
class QLineEdit;
class QPushButton;
class QStackedWidget;
class QTabWidget;
class QShowEvent;
class QEvent;
class QCloseEvent;
class LogWindow;
class WorkScrollArea;
class HintSplitter;
class WrappingLabel;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(QWidget* parent = nullptr);

protected:
    void showEvent(QShowEvent* event) override;
    void changeEvent(QEvent* event) override;
    void closeEvent(QCloseEvent* event) override;

private:
    friend struct MainWindowTestAccess;
    QWidget* createLandingPage();
    QWidget* createWorkspacePage();
    QWidget* createStartPage();
    QWidget* createReportPage();
    void createMenus();
    void applyInitialSize();
    void fitStartPage();
    void refreshVariantInfo();
    void refreshArchiveInfo();
    void refreshTexts();
    void showResult(const Result& result);
    void displayResult(const Result& result);
    void openLog();
    void applyArchive(const QString& path, const QList<TrainingVariant>& variants);
    void chooseArchive();
    bool loadArchive(const QString& path, bool showErrors = true);
    bool tryOpenArchive(const QString& directory);
    void updateVariantSelection(int index);
    std::optional<ConversionDirection> selectedDirection() const;
    void selectDirection(ConversionDirection direction);
    void beginWork();
    bool setupWorkspace(const TrainingVariant& variant);
    void continueWork();
    void returnToLanding();
    bool saveProgress(bool saveAs = false);
    void commitPendingInput();
    bool hasUnsavedChanges() const;
    QString suggestedProgressName() const;
    void updateWindowTitle();
    void resetWorkBaseline();
    bool confirmUnsavedChanges(bool replacingVariant = false);
    bool confirmStepChange(bool hasLaterInput);
    QList<QLineEdit*> reportFields() const;
    bool hasReportInput() const;
    void clearReport();
    QJsonObject workSnapshot() const;
    void openProgress();
    bool restoreProgress(const QJsonObject& data, const QString& progressPath);
    QJsonObject progressData(bool answersOnly = false) const;
    void createReport();
    QString reportHtml() const;
    void updateWorkflowState();
    void previousStep();
    void nextStep();
    void updateNavigation();

    QStackedWidget* m_pages;
    QLabel* m_archivePathLabel;
    QButtonGroup* m_directionButtons;
    QSpinBox* m_variantNumber;
    QLabel* m_variantCountLabel;
    WrappingLabel* m_workInstructions;
    QPushButton* m_acceptVariantButton;
    QPushButton* m_openArchiveButton;
    bool m_autoArchiveFailed = false;
    QLabel* m_landingDirection;
    QPushButton* m_beginButton;
    QPushButton* m_previousStepButton;
    QPushButton* m_saveStepButton;
    QPushButton* m_nextStepButton;

    QTabWidget* m_workflowTabs;
    QLabel* m_variantTitle;
    TaskImage* m_diagramLabel;
    QWidget* m_landingPage;
    HintSplitter* m_startSplitter;
    AutomatonEditor* m_sourceEditor;
    AutomatonEditor* m_targetEditor;

    QLineEdit* m_teacherName;
    QLineEdit* m_studentName;
    QLineEdit* m_group;
    QLineEdit* m_recordBook;

    LogWindow* m_logWindow = nullptr;
    QAction* m_russianAction;
    QAction* m_englishAction;
    bool m_ready = false;
    QAction* m_saveAction;
    QAction* m_saveAsAction;
    QList<TrainingVariant> m_variants;
    TrainingVariant m_currentVariant;
    QString m_archivePath;
    QString m_progressPath;
    QJsonObject m_savedWorkState;
    QTimer m_titleUpdate;
    bool m_initialSizeApplied = false;
    bool m_hasVariant = false;
    bool m_introCompleted = false;
};

#endif
