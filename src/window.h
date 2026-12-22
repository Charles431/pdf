#pragma once
#include "view.h"
#include "textpanel.h"
#include <QtWidgets>
namespace studio {
class BatchDialog;
class PageList : public QListWidget {
  public:
    std::function<void(int, int)> movePage;
    void dropEvent(QDropEvent* e) override {
        int i = currentRow(), j = indexAt(e->position().toPoint()).row();
        if (j < 0)
            j = count() - 1;
        e->ignore(); // Model changes only after a PDF transaction succeeds.
        if (i >= 0 && j >= 0 && i != j && movePage)
            movePage(i, j);
    }
};
class Studio : public QMainWindow {
  public:
    explicit Studio(QString dataFolder = {});
    QPointer<TextPanel> editor;
    void finishText();
    void startText(View* v, bool mark, bool fresh);
    void commitText(bool erase);
    QTabWidget* tabs;
    QTabBar *sections, *sideTabs;
    QWidget *top, *sidebar, *inspector, *home, *footer;
    QStackedWidget *ribbon, *panels;
    QLineEdit *query, *content;
    QDoubleSpinBox *sizeField, *xField, *yField, *scaleField;
    QSpinBox *pageField, *alpha;
    QComboBox* fonts;
    QListWidget *outline, *favorites, *results, *recent;
    PageList* thumbs;
    QLabel *status, *total, *zoomText, *title, *details, *hint;
    QPushButton *inkColor, *del, *apply, *theme;
    QFormLayout* form;
    QColor color = QColor("#087e79");
    QColor markColor = QColor(243, 154, 31, 155);
    QImage pendingImage;
    Change draft;
    QVariantList draftValues;
    QVariantList propertyValues() const;
    bool editMark = false, creating = false, dark = false, fullscreen = false;
    bool showSide = true;
    QSettings settings;
    QString recoveryDir;
    QPointer<View> previous;
    int thumbEpoch = 0;
    QSet<int> thumbJobs, thumbIcons;
    View* current() const { return static_cast<View*>(tabs->currentWidget()); }
    View* ready();
    void message(QString text);
    void warn(QString text);
    void setupUi();
    BatchDialog* batch = nullptr;
    void tools(int kind);
    void setTheme(bool value);
    void populateHome();
    void buildInspector();
    void toggleFull();
    void openFile(QString path = {}, bool recovered = false);
    void load(View* v, QString path, QByteArray password = {}, bool recovered = false);
    void saveProgress(View* v);
    void updateRecent(View* v);
    void updateTab(View* v);
    void switchTab();
    void position();
    void refreshSidebar();
    void thumbnails();
    void markPage();
    void printPreview();
    void runSearch();
    void scan(View* v, int serial, QString word, int start);
    void selectHit(int index);
    void changeZoom(double factor);
    void mode(Mode m);
    void setTool(Tool t);
    void gesture(View* v, Tool t, int page, const QPolygonF& pts);
    void inspectSelection(View* v, bool isMark, bool isNew);
    void applyEdit(bool erase = false);
    void restructure(bool merge);
    void chooseImage(bool signature);
    void pasteImage(bool placeNow = true);
    void stageImage(QImage image, bool signature, bool placeNow);
    void mutation(View* v, std::function<QByteArray(const Source&)> op, int go = -1, int movedFrom = -1);
    bool discardDraft();
    void pageAction(PageOp op, int target = 0);
    void extract(bool split);
    void undo(int step);
    bool save(View* v, bool as);
    bool confirm(View* v);
    void closeTab(int i);
    void recover();

  protected:
    void closeEvent(QCloseEvent*) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;
};
} // namespace studio
