#ifndef PDF_EXPORT_DIALOG_H_
#define PDF_EXPORT_DIALOG_H_

#include "ui_PdfExportDialog.h"
#include "PdfAssembler.h"
#include <QDialog>
#include <QSize>
#include <QString>

class PdfExportDialog : public QDialog
{
    Q_OBJECT
public:
    PdfExportDialog(
        QString const& default_path,
        QSize const& sample_pixel_size = QSize(),
        QWidget* parent = 0);

    QString outputPath() const;

    PdfExportOptions options() const;

private slots:
    void browse();

    void accept();

    void updateQualityEnabled();

    void updateSizePreview();

private:
    Ui::PdfExportDialog ui;
    QSize m_samplePixelSize;
};

#endif
