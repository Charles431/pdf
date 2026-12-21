#pragma once
#include <QtWidgets>
namespace studio {
class Studio;
class BatchDialog final : public QDialog {
  public:
    explicit BatchDialog(Studio* owner);
    ~BatchDialog() override;
    void choose(int kind);
    void enqueue(QString path, int currentPage = 0);
    bool running() const { return busy; }
    void stop();
    void reject() override;

  private:
    enum State { Waiting, Running, Success, Skipped, Failed, Cancelled, Previewed };
    struct Item {
        QString path;
        int page = 0;
        State state = Waiting;
        QString output, previewBase, text, message, area, setting;
        int kind = 0;
    };
    Studio* studio;
    QComboBox *action, *option, *range;
    QLineEdit *custom, *folder, *find;
    QTableWidget* table;
    QLabel *summary, *models, *status, *before, *after, *info;
    QPlainTextEdit* text;
    QStackedWidget* viewer;
    QProgressBar* progress;
    QPushButton *start, *cancel, *retry, *preview, *import, *open, *inspect;
    QWidget* setup;
    QProcess process;
    QList<Item> files;
    QTemporaryDir previews;
    std::unique_ptr<QTemporaryDir> stage;
    QJsonObject response;
    QString destination, stagePath, workerError;
    int active = -1, previewId = 0;
    bool busy = false, stopping = false, previewOnly = false;
    void refreshOptions();
    void importModels();
    QString modelFolder() const;
    void refreshModels();
    void begin(bool retryOnly, bool justPreview);
    void advance();
    void readOutput();
    void finish(bool ok);
    void setBusy(bool value);
    void updateRow(int row);
    void refreshDetails();
    void fullComparison();
    void resizeEvent(QResizeEvent* e) override;
    void updateSummary();
    void showImage(QLabel* label, const QString& path);
    QString publish(Item& item);
};
} // namespace studio
