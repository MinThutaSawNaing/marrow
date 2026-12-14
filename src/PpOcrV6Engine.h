#pragma once

#include "LayoutAnalyzer.h"

#include <QImage>
#include <QString>
#include <QVector>

#include <atomic>
#include <memory>

class PpOcrV6Engine {
public:
    struct Config {
        QString detModelPath;
        QString recModelPath;
        QString dictPath;
        int numThreads = 0;            // 0 = auto (hardware_concurrency)
        int detLimitSideLen = 1280;    // Max side length for detection resize
        float detThresh = 0.20f;       // Official PP-OCRv6_medium_det thresh
        float detBoxThresh = 0.45f;    // Official PP-OCRv6_medium_det box_thresh
        float detUnclipRatio = 1.40f;  // Official PP-OCRv6_medium_det unclip_ratio
        int detMaxCandidates = 3000;
        int recImgHeight = 48;         // Official PP-OCRv6_medium_rec height
        int recMaxWidth = 3200;
        int recBatchSize = 6;
        float recDropScore = 0.40f;
    };

    PpOcrV6Engine();
    ~PpOcrV6Engine();

    PpOcrV6Engine(const PpOcrV6Engine&) = delete;
    PpOcrV6Engine& operator=(const PpOcrV6Engine&) = delete;

    bool isLoaded() const;
    bool load(const Config& config, QString* errorOut = nullptr);
    void unload();

    // Runs PP-OCRv6_medium detection + recognition in native C++ on an RGB QImage.
    bool recognizeImage(const QImage& sourceImage,
                        QVector<LayoutAnalyzer::WordBox>& outBoxes,
                        const std::atomic<bool>* cancelFlag = nullptr,
                        QString* errorOut = nullptr);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};
