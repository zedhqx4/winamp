#pragma once

#include <QMetaType>
#include <QString>

struct TrackMetadata
{
    QString title;
    QString artist;
    QString album;
    QString albumArtist;
    QString genre;
    QString date;
    QString comment;
    QString codec;
    QString container;
    int trackNumber = 0;
    int trackTotal = 0;
    int discNumber = 0;
    int discTotal = 0;
    int bitRateKbps = 0;
    int sampleRate = 0;
    int channelCount = 0;
    int bitDepth = 0;

    bool isEmpty() const
    {
        return title.isEmpty() && artist.isEmpty() && album.isEmpty()
            && albumArtist.isEmpty() && genre.isEmpty() && date.isEmpty()
            && comment.isEmpty();
    }
};

Q_DECLARE_METATYPE(TrackMetadata)
