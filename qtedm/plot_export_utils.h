#pragma once

#include <QByteArray>
#include <QSet>
#include <QString>

class CartesianPlotElement;

enum class PlotDataExportFormat {
  kCsv,
  kSdds,
};

/* Reserve a unique name without dropping any trace or pen data. */
QString uniquePlotColumnName(const QString &base, QSet<QString> &used);

QByteArray serializeCartesianPlotData(const CartesianPlotElement &plot,
    PlotDataExportFormat format, QString *errorMessage = nullptr);

bool writeCartesianPlotData(const CartesianPlotElement &plot,
    const QString &path, PlotDataExportFormat format,
    QString *errorMessage = nullptr);
