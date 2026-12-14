#include "PpOcrV6Engine.h"

#include <onnxruntime_cxx_api.h>

#include <QFile>
#include <QFileInfo>
#include <QPointF>
#include <QTextStream>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numeric>
#include <string>
#include <thread>
#include <vector>

namespace {

struct QuadBox {
    std::array<QPointF, 4> pts; // Ordered: TL, TR, BR, BL
    float score = 0.0f;
};

struct Pt2d {
    double x = 0.0;
    double y = 0.0;
};

double cross2d(const Pt2d& o, const Pt2d& a, const Pt2d& b) {
    return (a.x - o.x) * (b.y - o.y) - (a.y - o.y) * (b.x - o.x);
}

std::vector<Pt2d> convexHull(std::vector<Pt2d> pts) {
    if (pts.size() <= 2) return pts;
    std::sort(pts.begin(), pts.end(), [](const Pt2d& a, const Pt2d& b) {
        if (a.x != b.x) return a.x < b.x;
        return a.y < b.y;
    });
    std::vector<Pt2d> hull;
    hull.reserve(pts.size() * 2);
    for (const Pt2d& p : pts) {
        while (hull.size() >= 2 && cross2d(hull[hull.size() - 2], hull.back(), p) <= 0.0) {
            hull.pop_back();
        }
        hull.push_back(p);
    }
    const size_t lowerSize = hull.size();
    for (int i = static_cast<int>(pts.size()) - 2; i >= 0; --i) {
        const Pt2d& p = pts[i];
        while (hull.size() > lowerSize && cross2d(hull[hull.size() - 2], hull.back(), p) <= 0.0) {
            hull.pop_back();
        }
        hull.push_back(p);
    }
    if (hull.size() > 1) hull.pop_back();
    return hull;
}

struct MinRect {
    double cx = 0.0;
    double cy = 0.0;
    double w = 0.0;
    double h = 0.0;
    double ux = 1.0;
    double uy = 0.0;
    bool valid = false;
};

MinRect minAreaRectFromHull(const std::vector<Pt2d>& hull) {
    MinRect best;
    if (hull.empty()) return best;
    if (hull.size() == 1) {
        best.cx = hull[0].x;
        best.cy = hull[0].y;
        best.w = 1.0;
        best.h = 1.0;
        best.valid = true;
        return best;
    }

    double bestArea = 1e30;
    const size_t n = hull.size();
    for (size_t i = 0; i < n; ++i) {
        const Pt2d& p1 = hull[i];
        const Pt2d& p2 = hull[(i + 1) % n];
        const double dx = p2.x - p1.x;
        const double dy = p2.y - p1.y;
        const double len = std::hypot(dx, dy);
        if (len < 1e-6) continue;

        const double ux = dx / len;
        const double uy = dy / len;
        const double vx = -uy;
        const double vy = ux;

        double minU = 1e30, maxU = -1e30;
        double minV = 1e30, maxV = -1e30;
        for (const Pt2d& p : hull) {
            const double pu = p.x * ux + p.y * uy;
            const double pv = p.x * vx + p.y * vy;
            minU = std::min(minU, pu);
            maxU = std::max(maxU, pu);
            minV = std::min(minV, pv);
            maxV = std::max(maxV, pv);
        }

        const double w = maxU - minU;
        const double h = maxV - minV;
        const double area = w * h;
        if (area < bestArea) {
            bestArea = area;
            const double cu = 0.5 * (minU + maxU);
            const double cv = 0.5 * (minV + maxV);
            best.cx = cu * ux + cv * vx;
            best.cy = cu * uy + cv * vy;
            best.w = w;
            best.h = h;
            best.ux = ux;
            best.uy = uy;
            best.valid = true;
        }
    }
    return best;
}

std::array<QPointF, 4> orderQuadClockwise(std::array<QPointF, 4> pts) {
    // Sort by x ascending to split left pair vs right pair (matches PaddleOCR order_points_clockwise)
    std::sort(pts.begin(), pts.end(), [](const QPointF& a, const QPointF& b) {
        if (std::abs(a.x() - b.x()) > 1e-4) return a.x() < b.x();
        return a.y() < b.y();
    });

    QPointF tl = pts[0], bl = pts[1];
    if (bl.y() < tl.y()) std::swap(tl, bl);

    QPointF tr = pts[2], br = pts[3];
    if (br.y() < tr.y()) std::swap(tr, br);

    return {tl, tr, br, bl};
}

inline double distPt(const QPointF& a, const QPointF& b) {
    return std::hypot(a.x() - b.x(), a.y() - b.y());
}

// Bilinear sample from QImage (Format_RGB888) returning BGR floats in [0..255]
inline void sampleRgbBilinear(const QImage& img, double x, double y, float& outB, float& outG, float& outR) {
    const int w = img.width();
    const int h = img.height();
    x = std::clamp(x, 0.0, double(w - 1));
    y = std::clamp(y, 0.0, double(h - 1));

    const int x0 = static_cast<int>(std::floor(x));
    const int y0 = static_cast<int>(std::floor(y));
    const int x1 = std::min(x0 + 1, w - 1);
    const int y1 = std::min(y0 + 1, h - 1);

    const float fx = static_cast<float>(x - x0);
    const float fy = static_cast<float>(y - y0);
    const float w00 = (1.0f - fx) * (1.0f - fy);
    const float w10 = fx * (1.0f - fy);
    const float w01 = (1.0f - fx) * fy;
    const float w11 = fx * fy;

    const uchar* row0 = img.constScanLine(y0);
    const uchar* row1 = img.constScanLine(y1);
    const uchar* p00 = row0 + x0 * 3;
    const uchar* p10 = row0 + x1 * 3;
    const uchar* p01 = row1 + x0 * 3;
    const uchar* p11 = row1 + x1 * 3;

    outR = p00[0] * w00 + p10[0] * w10 + p01[0] * w01 + p11[0] * w11;
    outG = p00[1] * w00 + p10[1] * w10 + p01[1] * w01 + p11[1] * w11;
    outB = p00[2] * w00 + p10[2] * w10 + p01[2] * w01 + p11[2] * w11;
}

struct RecCrop {
    int boxIndex = 0;
    int width = 0;
    int height = 48;
    // Stored as CHW normalized float32 (3 * height * width), BGR order
    std::vector<float> chwData;
};

RecCrop extractAndPrepareCrop(const QImage& rgbImg,
                              const QuadBox& box,
                              int boxIndex,
                              int targetH,
                              int maxW) {
    const QPointF& tl = box.pts[0];
    const QPointF& tr = box.pts[1];
    const QPointF& br = box.pts[2];
    const QPointF& bl = box.pts[3];

    const double topW = distPt(tl, tr);
    const double botW = distPt(bl, br);
    const double leftH = distPt(tl, bl);
    const double rightH = distPt(tr, br);

    const double rawW = std::max(1.0, std::max(topW, botW));
    const double rawH = std::max(1.0, std::max(leftH, rightH));

    // Rotate vertical text crops 90 degrees CCW (matches PaddleOCR get_rotate_crop_image)
    const bool rotate90 = (rawH / rawW >= 1.5);
    const double effW = rotate90 ? rawH : rawW;
    const double effH = rotate90 ? rawW : rawH;

    const int resizedW = std::clamp(
        static_cast<int>(std::ceil(double(targetH) * (effW / std::max(1.0, effH)))),
        1, maxW);

    RecCrop crop;
    crop.boxIndex = boxIndex;
    crop.width = resizedW;
    crop.height = targetH;
    crop.chwData.resize(static_cast<size_t>(3) * targetH * resizedW);

    const size_t planeSize = static_cast<size_t>(targetH) * resizedW;
    float* chB = crop.chwData.data();
    float* chG = chB + planeSize;
    float* chR = chG + planeSize;

    for (int y = 0; y < targetH; ++y) {
        const double ny = (y + 0.5) / double(targetH);
        for (int x = 0; x < resizedW; ++x) {
            const double nx = (x + 0.5) / double(resizedW);

            // Map normalized (nx, ny) -> quad (u, v)
            // If rotated 90 deg CCW: new x goes along old bottom-to-top or top-to-bottom:
            // Standard cv2.ROTATE_90_COUNTERCLOCKWISE maps (nx, ny) -> u = 1 - ny, v = nx
            const double u = rotate90 ? (1.0 - ny) : nx;
            const double v = rotate90 ? nx : ny;

            const double sx = (1.0 - u) * (1.0 - v) * tl.x()
                            + u * (1.0 - v) * tr.x()
                            + u * v * br.x()
                            + (1.0 - u) * v * bl.x();
            const double sy = (1.0 - u) * (1.0 - v) * tl.y()
                            + u * (1.0 - v) * tr.y()
                            + u * v * br.y()
                            + (1.0 - u) * v * bl.y();

            float b = 0.0f, g = 0.0f, r = 0.0f;
            sampleRgbBilinear(rgbImg, sx, sy, b, g, r);

            const size_t idx = static_cast<size_t>(y) * resizedW + x;
            chB[idx] = (b / 255.0f - 0.5f) / 0.5f;
            chG[idx] = (g / 255.0f - 0.5f) / 0.5f;
            chR[idx] = (r / 255.0f - 0.5f) / 0.5f;
        }
    }
    return crop;
}

} // namespace

struct PpOcrV6Engine::Impl {
    Config cfg;
    Ort::Env env{ORT_LOGGING_LEVEL_WARNING, "PP-OCRv6_medium"};
    std::unique_ptr<Ort::Session> detSession;
    std::unique_ptr<Ort::Session> recSession;
    std::string detInputName;
    std::string detOutputName;
    std::string recInputName;
    std::string recOutputName;
    QVector<QString> dict;
    bool loaded = false;

    QVector<QuadBox> detectTextBoxes(const QImage& rgbImg) const;
};

PpOcrV6Engine::PpOcrV6Engine()
    : m_impl(std::make_unique<Impl>()) {}

PpOcrV6Engine::~PpOcrV6Engine() = default;

bool PpOcrV6Engine::isLoaded() const {
    return m_impl && m_impl->loaded;
}

void PpOcrV6Engine::unload() {
    if (!m_impl) return;
    m_impl->detSession.reset();
    m_impl->recSession.reset();
    m_impl->dict.clear();
    m_impl->loaded = false;
}

bool PpOcrV6Engine::load(const Config& config, QString* errorOut) {
    unload();
    m_impl->cfg = config;

    if (!QFileInfo::exists(config.detModelPath)) {
        if (errorOut) *errorOut = QStringLiteral("Detection model not found: %1").arg(config.detModelPath);
        return false;
    }
    if (!QFileInfo::exists(config.recModelPath)) {
        if (errorOut) *errorOut = QStringLiteral("Recognition model not found: %1").arg(config.recModelPath);
        return false;
    }
    if (!QFileInfo::exists(config.dictPath)) {
        if (errorOut) *errorOut = QStringLiteral("Character dictionary not found: %1").arg(config.dictPath);
        return false;
    }

    // Load UTF-8 character dictionary (index 0 = CTC blank, 1..N = dict lines, N+1 = space)
    QFile dictFile(config.dictPath);
    if (!dictFile.open(QIODevice::ReadOnly | QIODevice::Text)) {
        if (errorOut) *errorOut = QStringLiteral("Unable to open dictionary: %1").arg(config.dictPath);
        return false;
    }
    m_impl->dict.clear();
    m_impl->dict.reserve(19000);
    m_impl->dict.append(QString()); // index 0 = CTC blank

    QTextStream ts(&dictFile);
    ts.setEncoding(QStringConverter::Utf8);
    while (!ts.atEnd()) {
        QString line = ts.readLine();
        if (!line.isEmpty() && line.endsWith(QChar('\r'))) {
            line.chop(1);
        }
        m_impl->dict.append(line);
    }
    m_impl->dict.append(QStringLiteral(" ")); // Trailing space token (use_space_char=True)

    try {
        Ort::SessionOptions opts;
        int threads = config.numThreads;
        if (threads <= 0) {
            threads = static_cast<int>(std::thread::hardware_concurrency());
            if (threads <= 0) threads = 4;
            threads = std::min(threads, 8);
        }
        opts.SetIntraOpNumThreads(threads);
        opts.SetInterOpNumThreads(1);
        opts.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);

        const std::wstring detW = config.detModelPath.toStdWString();
        const std::wstring recW = config.recModelPath.toStdWString();
        m_impl->detSession = std::make_unique<Ort::Session>(m_impl->env, detW.c_str(), opts);
        m_impl->recSession = std::make_unique<Ort::Session>(m_impl->env, recW.c_str(), opts);

        Ort::AllocatorWithDefaultOptions alloc;
        m_impl->detInputName = m_impl->detSession->GetInputNameAllocated(0, alloc).get();
        m_impl->detOutputName = m_impl->detSession->GetOutputNameAllocated(0, alloc).get();
        m_impl->recInputName = m_impl->recSession->GetInputNameAllocated(0, alloc).get();
        m_impl->recOutputName = m_impl->recSession->GetOutputNameAllocated(0, alloc).get();
    } catch (const Ort::Exception& ex) {
        unload();
        if (errorOut) *errorOut = QStringLiteral("ONNX Runtime failed to load PP-OCRv6_medium: %1").arg(QString::fromUtf8(ex.what()));
        return false;
    } catch (const std::exception& ex) {
        unload();
        if (errorOut) *errorOut = QStringLiteral("Failed to load PP-OCRv6_medium: %1").arg(QString::fromUtf8(ex.what()));
        return false;
    }

    m_impl->loaded = true;
    return true;
}

QVector<QuadBox> PpOcrV6Engine::Impl::detectTextBoxes(const QImage& rgbImg) const {
    const int origW = rgbImg.width();
    const int origH = rgbImg.height();
    if (origW <= 0 || origH <= 0) return {};

    // Resize image preserving aspect ratio (limit_type = max, multiple of 32)
    double ratio = 1.0;
    const int maxSide = std::max(origW, origH);
    if (maxSide > cfg.detLimitSideLen) {
        ratio = double(cfg.detLimitSideLen) / double(maxSide);
    }
    int resizeW = std::max(32, static_cast<int>(std::llround((origW * ratio) / 32.0)) * 32);
    int resizeH = std::max(32, static_cast<int>(std::llround((origH * ratio) / 32.0)) * 32);

    const QImage resized = rgbImg.scaled(resizeW, resizeH, Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                                 .convertToFormat(QImage::Format_RGB888);

    const size_t planeSize = static_cast<size_t>(resizeH) * resizeW;
    std::vector<float> inputData(3 * planeSize);
    float* chB = inputData.data();
    float* chG = chB + planeSize;
    float* chR = chG + planeSize;

    // Official PP-OCRv6_medium_det NormalizeImage (img_mode: BGR, mean=[0.485,0.456,0.406], std=[0.229,0.224,0.225])
    constexpr float kScale = 1.0f / 255.0f;
    constexpr float kMean0 = 0.485f, kMean1 = 0.456f, kMean2 = 0.406f;
    constexpr float kInvStd0 = 1.0f / 0.229f, kInvStd1 = 1.0f / 0.224f, kInvStd2 = 1.0f / 0.225f;

    for (int y = 0; y < resizeH; ++y) {
        const uchar* row = resized.constScanLine(y);
        const size_t rowOff = static_cast<size_t>(y) * resizeW;
        for (int x = 0; x < resizeW; ++x) {
            const float r = row[x * 3 + 0] * kScale;
            const float g = row[x * 3 + 1] * kScale;
            const float b = row[x * 3 + 2] * kScale;
            chB[rowOff + x] = (b - kMean0) * kInvStd0;
            chG[rowOff + x] = (g - kMean1) * kInvStd1;
            chR[rowOff + x] = (r - kMean2) * kInvStd2;
        }
    }

    const std::array<int64_t, 4> inputShape{1, 3, resizeH, resizeW};
    Ort::MemoryInfo memInfo = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
    Ort::Value inputTensor = Ort::Value::CreateTensor<float>(
        memInfo, inputData.data(), inputData.size(), inputShape.data(), inputShape.size());

    const char* inNames[] = {detInputName.c_str()};
    const char* outNames[] = {detOutputName.c_str()};
    auto outputs = detSession->Run(Ort::RunOptions{nullptr}, inNames, &inputTensor, 1, outNames, 1);

    const float* probMap = outputs[0].GetTensorData<float>();
    const auto outShape = outputs[0].GetTensorTypeAndShapeInfo().GetShape();
    const int mapH = (outShape.size() >= 4) ? static_cast<int>(outShape[2]) : resizeH;
    const int mapW = (outShape.size() >= 4) ? static_cast<int>(outShape[3]) : resizeW;

    // DBPostProcess: connected components on binary mask (prob > detThresh)
    std::vector<uint8_t> visited(static_cast<size_t>(mapH) * mapW, 0);
    std::vector<int> queue;
    queue.reserve(4096);
    std::vector<int> compPixels;
    compPixels.reserve(4096);

    QVector<QuadBox> boxes;
    const double scaleX = double(origW) / double(mapW);
    const double scaleY = double(origH) / double(mapH);

    static constexpr int kDx[8] = {-1, 0, 1, -1, 1, -1, 0, 1};
    static constexpr int kDy[8] = {-1, -1, -1, 0, 0, 1, 1, 1};

    for (int y = 0; y < mapH; ++y) {
        for (int x = 0; x < mapW; ++x) {
            const int startIdx = y * mapW + x;
            if (visited[startIdx] || probMap[startIdx] <= cfg.detThresh) continue;

            queue.clear();
            compPixels.clear();
            visited[startIdx] = 1;
            queue.push_back(startIdx);

            int minX = x, maxX = x, minY = y, maxY = y;
            double probSum = 0.0;

            for (size_t qi = 0; qi < queue.size(); ++qi) {
                const int cur = queue[qi];
                compPixels.push_back(cur);
                probSum += probMap[cur];

                const int cx = cur % mapW;
                const int cy = cur / mapW;
                if (cx < minX) minX = cx;
                if (cx > maxX) maxX = cx;
                if (cy < minY) minY = cy;
                if (cy > maxY) maxY = cy;

                for (int k = 0; k < 8; ++k) {
                    const int nx = cx + kDx[k];
                    const int ny = cy + kDy[k];
                    if (nx < 0 || nx >= mapW || ny < 0 || ny >= mapH) continue;
                    const int nIdx = ny * mapW + nx;
                    if (!visited[nIdx] && probMap[nIdx] > cfg.detThresh) {
                        visited[nIdx] = 1;
                        queue.push_back(nIdx);
                    }
                }
            }

            if (compPixels.size() < 6) continue;
            const int bw = maxX - minX + 1;
            const int bh = maxY - minY + 1;
            if (std::min(bw, bh) < 3) continue;

            // Mean probability over component (fast & accurate DB box score)
            const float meanScore = static_cast<float>(probSum / double(compPixels.size()));
            if (meanScore < cfg.detBoxThresh) continue;

            // Collect boundary pixels of the component for exact convex hull
            std::vector<Pt2d> boundary;
            boundary.reserve(compPixels.size() / 2 + 8);
            for (const int idx : compPixels) {
                const int px = idx % mapW;
                const int py = idx / mapW;
                const bool isBorder =
                    (px == 0 || px == mapW - 1 || py == 0 || py == mapH - 1 ||
                     probMap[idx - 1] <= cfg.detThresh || probMap[idx + 1] <= cfg.detThresh ||
                     probMap[idx - mapW] <= cfg.detThresh || probMap[idx + mapW] <= cfg.detThresh);
                if (isBorder) {
                    boundary.push_back({double(px), double(py)});
                }
            }
            if (boundary.size() < 3) continue;

            const std::vector<Pt2d> hull = convexHull(std::move(boundary));
            const MinRect mr = minAreaRectFromHull(hull);
            if (!mr.valid || std::min(mr.w, mr.h) < 3.0) continue;

            // Vatti polygon unclip expansion for rotated rectangle:
            // distance = area * unclip_ratio / perimeter
            const double area = mr.w * mr.h;
            const double perim = 2.0 * (mr.w + mr.h);
            const double d = (perim > 1e-6) ? (area * cfg.detUnclipRatio / perim) : 0.0;

            const double hw = mr.w * 0.5 + d;
            const double hh = mr.h * 0.5 + d;
            const double vx = -mr.uy;
            const double vy = mr.ux;

            std::array<QPointF, 4> corners;
            const double signs[4][2] = {{-1.0, -1.0}, {1.0, -1.0}, {1.0, 1.0}, {-1.0, 1.0}};
            for (int c = 0; c < 4; ++c) {
                const double px = std::clamp(mr.cx + signs[c][0] * hw * mr.ux + signs[c][1] * hh * vx,
                                             0.0, double(mapW));
                const double py = std::clamp(mr.cy + signs[c][0] * hw * mr.uy + signs[c][1] * hh * vy,
                                             0.0, double(mapH));
                corners[c] = QPointF(std::clamp(px * scaleX, 0.0, double(origW)),
                                     std::clamp(py * scaleY, 0.0, double(origH)));
            }

            QuadBox qb;
            qb.pts = orderQuadClockwise(corners);
            qb.score = meanScore;

            const double finalW = std::max(distPt(qb.pts[0], qb.pts[1]), distPt(qb.pts[3], qb.pts[2]));
            const double finalH = std::max(distPt(qb.pts[0], qb.pts[3]), distPt(qb.pts[1], qb.pts[2]));
            if (finalW < 4.0 || finalH < 4.0) continue;

            boxes.append(qb);
            if (boxes.size() >= cfg.detMaxCandidates) break;
        }
        if (boxes.size() >= cfg.detMaxCandidates) break;
    }

    // Reading-order sort: top-to-bottom, left-to-right
    std::sort(boxes.begin(), boxes.end(), [](const QuadBox& a, const QuadBox& b) {
        if (std::abs(a.pts[0].y() - b.pts[0].y()) > 10.0) {
            return a.pts[0].y() < b.pts[0].y();
        }
        return a.pts[0].x() < b.pts[0].x();
    });
    return boxes;
}

bool PpOcrV6Engine::recognizeImage(const QImage& sourceImage,
                                   QVector<LayoutAnalyzer::WordBox>& outBoxes,
                                   const std::atomic<bool>* cancelFlag,
                                   QString* errorOut) {
    outBoxes.clear();
    if (!isLoaded()) {
        if (errorOut) *errorOut = QStringLiteral("PP-OCRv6_medium engine is not loaded.");
        return false;
    }
    if (sourceImage.isNull()) {
        if (errorOut) *errorOut = QStringLiteral("Invalid empty image.");
        return false;
    }

    const QImage rgbImg = (sourceImage.format() == QImage::Format_RGB888)
        ? sourceImage
        : sourceImage.convertToFormat(QImage::Format_RGB888);

    try {
        const QVector<QuadBox> quads = m_impl->detectTextBoxes(rgbImg);
        if (quads.isEmpty()) {
            return true;
        }
        if (cancelFlag && cancelFlag->load()) {
            return false;
        }

        // Prepare rotated crops & sort by width for efficient batched recognition
        std::vector<RecCrop> crops;
        crops.reserve(quads.size());
        for (int i = 0; i < quads.size(); ++i) {
            crops.push_back(extractAndPrepareCrop(
                rgbImg, quads[i], i, m_impl->cfg.recImgHeight, m_impl->cfg.recMaxWidth));
        }

        std::sort(crops.begin(), crops.end(), [](const RecCrop& a, const RecCrop& b) {
            return a.width < b.width;
        });

        Ort::MemoryInfo memInfo = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);
        const char* inNames[] = {m_impl->recInputName.c_str()};
        const char* outNames[] = {m_impl->recOutputName.c_str()};

        const int batchSize = std::max(1, m_impl->cfg.recBatchSize);
        const int targetH = m_impl->cfg.recImgHeight;
        const int dictSize = m_impl->dict.size();

        for (size_t start = 0; start < crops.size(); start += batchSize) {
            if (cancelFlag && cancelFlag->load()) {
                return false;
            }
            const size_t end = std::min(crops.size(), start + batchSize);
            const int B = static_cast<int>(end - start);

            int maxBatchW = 320;
            for (size_t i = start; i < end; ++i) {
                maxBatchW = std::max(maxBatchW, crops[i].width);
            }
            // Align width to multiple of 8 for SIMD/ONNX efficiency
            maxBatchW = ((maxBatchW + 7) / 8) * 8;
            maxBatchW = std::min(maxBatchW, m_impl->cfg.recMaxWidth);

            const size_t samplePlane = static_cast<size_t>(targetH) * maxBatchW;
            const size_t sampleStride = 3 * samplePlane;
            std::vector<float> batchTensorData(static_cast<size_t>(B) * sampleStride, 0.0f);

            for (int bi = 0; bi < B; ++bi) {
                const RecCrop& crop = crops[start + bi];
                const int copyW = std::min(crop.width, maxBatchW);
                const size_t srcPlane = static_cast<size_t>(targetH) * crop.width;
                float* dstBase = batchTensorData.data() + static_cast<size_t>(bi) * sampleStride;

                for (int c = 0; c < 3; ++c) {
                    const float* srcCh = crop.chwData.data() + static_cast<size_t>(c) * srcPlane;
                    float* dstCh = dstBase + static_cast<size_t>(c) * samplePlane;
                    for (int y = 0; y < targetH; ++y) {
                        std::copy_n(srcCh + static_cast<size_t>(y) * crop.width,
                                    copyW,
                                    dstCh + static_cast<size_t>(y) * maxBatchW);
                    }
                }
            }

            const std::array<int64_t, 4> inShape{B, 3, targetH, maxBatchW};
            Ort::Value inputTensor = Ort::Value::CreateTensor<float>(
                memInfo, batchTensorData.data(), batchTensorData.size(), inShape.data(), inShape.size());

            auto outputs = m_impl->recSession->Run(
                Ort::RunOptions{nullptr}, inNames, &inputTensor, 1, outNames, 1);

            const float* probs = outputs[0].GetTensorData<float>();
            const auto outShape = outputs[0].GetTensorTypeAndShapeInfo().GetShape();
            if (outShape.size() != 3) continue;

            const int T = static_cast<int>(outShape[1]);
            const int C = static_cast<int>(outShape[2]);

            for (int bi = 0; bi < B; ++bi) {
                const float* seqPtr = probs + static_cast<size_t>(bi) * T * C;
                QString decoded;
                double scoreSum = 0.0;
                int charCount = 0;
                int prevIdx = 0;

                for (int t = 0; t < T; ++t) {
                    const float* row = seqPtr + static_cast<size_t>(t) * C;
                    int bestIdx = 0;
                    float bestVal = row[0];
                    for (int c = 1; c < C; ++c) {
                        if (row[c] > bestVal) {
                            bestVal = row[c];
                            bestIdx = c;
                        }
                    }

                    // Convert logit to probability if model outputs unnormalized logits
                    float prob = bestVal;
                    if (bestVal < 0.0f || bestVal > 1.001f) {
                        double denom = 0.0;
                        for (int c = 0; c < C; ++c) {
                            denom += std::exp(double(row[c] - bestVal));
                        }
                        prob = static_cast<float>(1.0 / std::max(1e-12, denom));
                    }

                    if (bestIdx > 0 && bestIdx != prevIdx) {
                        if (bestIdx < dictSize) {
                            decoded.append(m_impl->dict[bestIdx]);
                            scoreSum += prob;
                            ++charCount;
                        }
                    }
                    prevIdx = bestIdx;
                }

                const double avgScore = (charCount > 0) ? (scoreSum / charCount) : 0.0;
                decoded = decoded.trimmed();
                if (decoded.isEmpty() || avgScore < m_impl->cfg.recDropScore) {
                    continue;
                }

                const QuadBox& qb = quads[crops[start + bi].boxIndex];
                double x1 = qb.pts[0].x(), x2 = qb.pts[0].x();
                double y1 = qb.pts[0].y(), y2 = qb.pts[0].y();
                for (int k = 1; k < 4; ++k) {
                    x1 = std::min(x1, qb.pts[k].x());
                    x2 = std::max(x2, qb.pts[k].x());
                    y1 = std::min(y1, qb.pts[k].y());
                    y2 = std::max(y2, qb.pts[k].y());
                }

                LayoutAnalyzer::WordBox wb;
                wb.text = decoded;
                wb.confidence = avgScore;
                wb.x1 = x1;
                wb.y1 = y1;
                wb.x2 = x2;
                wb.y2 = y2;
                outBoxes.append(wb);
            }
        }
    } catch (const Ort::Exception& ex) {
        if (errorOut) *errorOut = QStringLiteral("ONNX Runtime inference error: %1").arg(QString::fromUtf8(ex.what()));
        return false;
    } catch (const std::exception& ex) {
        if (errorOut) *errorOut = QStringLiteral("PP-OCRv6_medium error: %1").arg(QString::fromUtf8(ex.what()));
        return false;
    }

    return true;
}
