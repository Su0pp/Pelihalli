#pragma once

#include <QImage>
#include <QImageReader>
#include <QPainter>
#include <QPainterPath>
#include <QQuickImageProvider>
#include <QUrl>

#include "scaledload.h"

// image://art/<radius>/<path>: a picture from disk, cropped to fill sourceSize, with
// rounded corners. Rounding here instead of with a mask in the scene keeps a grid of
// hundreds of covers to one plain texture each.
class ArtProvider : public QQuickImageProvider
{
public:
    ArtProvider() : QQuickImageProvider(QQuickImageProvider::Image, QQmlImageProviderBase::ForceAsynchronousImageLoading) {}

    QImage requestImage(const QString &id, QSize *size, const QSize &want) override
    {
        const int slash = int(id.indexOf(u'/'));
        const double radius = id.left(slash).toDouble();
        QImageReader reader(QUrl::fromPercentEncoding(id.mid(slash + 1).toUtf8()));
        reader.setAutoTransform(true);
        reader.setDecideFormatFromContent(true); // covers are often misnamed
        const QSize full = reader.size();
        if (want.width() > 0 && want.height() <= 0 && full.width() > want.width()) // only as wide as asked
            reader.setScaledSize(QSize(want.width(), qMax(1, qRound(double(full.height()) * want.width() / full.width()))));
        else if (full.isValid() && !want.isEmpty() && scalesWhileLoading(reader)
            && full.width() > want.width() && full.height() > want.height())
            reader.setScaledSize(full.scaled(want, Qt::KeepAspectRatioByExpanding));
        QImage img = reader.read();
        if (img.isNull())
            return {};
        if (!want.isEmpty()) {
            img = img.scaled(want, Qt::KeepAspectRatioByExpanding, Qt::SmoothTransformation);
            img = img.copy((img.width() - want.width()) / 2, (img.height() - want.height()) / 2, want.width(), want.height());
        }
        if (radius > 0) {
            QImage out(img.size(), QImage::Format_ARGB32_Premultiplied);
            out.fill(Qt::transparent);
            QPainter p(&out);
            p.setRenderHint(QPainter::Antialiasing);
            p.setBrush(QBrush(img));
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(out.rect(), radius, radius);
            p.end();
            img = out;
        }
        if (size)
            *size = img.size();
        return img;
    }
};
