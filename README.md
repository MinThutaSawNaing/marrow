<div align="center">

<img src="assets/readme_banner.svg" alt="Marrow — Document to Markdown & LLM Token Optimizer" width="100%"/>

<br/><br/>

[![Microsoft Store](https://img.shields.io/badge/Microsoft_Store-Official-C1FF72?style=for-the-badge&logo=microsoftstore&logoColor=1D1D1D&labelColor=1D1D1D)](https://apps.microsoft.com/detail/9N9P2N7BGJL1?hl=en-us&gl=MM&ocid=pdpsharez)
[![Download Windows MSIX](https://img.shields.io/badge/Download-Windows_MSIX_v2.0.0-C1FF72?style=for-the-badge&logo=windows&logoColor=1D1D1D&labelColor=1D1D1D)](https://github.com/MinThutaSawNaing/marrow/releases/latest)
[![Engine](https://img.shields.io/badge/OCR_Engine-PP--OCRv6__medium-0097B2?style=for-the-badge&labelColor=1D1D1D)](https://github.com/MinThutaSawNaing/marrow/releases/latest)
[![Native C++20](https://img.shields.io/badge/Stack-C++20_%C2%B7_Qt6_%C2%B7_ONNX-52BE23?style=for-the-badge&labelColor=1D1D1D)](#architecture)
[![License](https://img.shields.io/badge/License-Apache_2.0-7ED957?style=for-the-badge&labelColor=1D1D1D)](LICENSE)

**Extract the essence of Photos, PDFs, and Word documents into clean, compact Markdown — 100% locally.**  
Built in native **C++20 + Qt6** with an in-process **PP-OCRv6_medium (ONNX Runtime)** engine. Zero Python. Zero cloud uploads.

[Download Installer](#-download) · [Why Marrow?](#-why-marrow) · [Workflows](#-three-one-click-workflows) · [Build from Source](#-build-from-source-windows)

</div>

---

## ⬇ Download

Install **Marrow** directly from the official **[Microsoft Store](https://apps.microsoft.com/detail/9N9P2N7BGJL1?hl=en-us&gl=MM&ocid=pdpsharez)** for automatic updates, or grab the standalone Windows MSIX package (`x64`) from the **[Releases](https://github.com/MinThutaSawNaing/marrow/releases/latest)** tab — no Python, no CUDA setup, and no external dependencies required:

| Package | Platform | Includes | Link |
| :--- | :--- | :--- | :--- |
| **Microsoft Store (Official)** | Windows 10 / 11 (x64) | Official store listing with automatic updates, Qt6 runtime, ONNX Runtime, and bundled `PP-OCRv6_medium` models | [**Get it from Microsoft Store →**](https://apps.microsoft.com/detail/9N9P2N7BGJL1?hl=en-us&gl=MM&ocid=pdpsharez) |
| **`Marrow_2.0.0.0_x64.msix`** | Windows 10 / 11 (x64) | Native `Marrow.exe`, Qt6 runtime, ONNX Runtime, and bundled `PP-OCRv6_medium` models | [**Download Latest Release →**](https://github.com/MinThutaSawNaing/marrow/releases/latest) |

---

## ⚡ Why Marrow?

Feeding raw screenshots, scanned PDFs, or bloated Word files directly into frontier LLMs burns thousands of unnecessary vision and formatting tokens — and leaks sensitive files to third-party servers.

**Marrow** runs an in-process **PP-OCRv6_medium** neural pipeline on your own CPU to strip documents down to crisp, structure-preserving Markdown before you ever paste into ChatGPT, Claude, or Gemini:

| Input Source | Typical Raw LLM Cost | Marrow Clean Markdown | What Marrow Preserves |
| :--- | :--- | :--- | :--- |
| **Photo / Screenshot** | ~1,100–2,500 vision tokens | ~120–350 text tokens | Reading order, headings, paragraphs, code & tables |
| **Multi-Page PDF** | ~1,500+ vision tokens / page | ~200–450 text tokens / page | Native WinRT rasterization + interactive layout boxes |
| **Word (`.docx` / `.rtf`)** | Bloated XML + unindexed images | Compact GFM Markdown | Headings, GFM tables, nested lists, links & **embedded image OCR** |

> Marrow includes a live **Token Telemetry** badge in the editor showing your exact Markdown token count and estimated token reduction in real time.

---

## 🧭 Three One-Click Workflows

Marrow opens into a fast, distraction-free **Split-Launcher Main Menu** (`1280 × 640`) with keyboard shortcuts (`1`, `2`, `3`) and an auto-routing drag-and-drop bar:

### `1` · Photo → Text / MD
- Drag & drop or batch-load `.png`, `.jpg`, `.jpeg`, `.webp`, `.bmp`, `.tif` files.
- Powered by in-process **PP-OCRv6_medium** (`det` + `rec`, 50+ languages, 18,708 characters).
- Toggle **Layout Boxes** directly over the source image to inspect detected regions and confidence.

### `2` · PDF → MD
- Native Windows 10/11 **`Windows.Data.Pdf`** renderer running on a dedicated MTA worker thread for silky-smooth UI responsiveness.
- Rasterizes pages at ~211 DPI directly into `PP-OCRv6_medium` and assembles clean, multi-page Markdown.

### `3` · Word → MD *(with Inline Image OCR)*
- Pure C++ `.docx` parser (`QZipReader` + `QXmlStreamReader`) plus native `.rtf` support and `.doc` fallback.
- Converts headings, GFM tables, nested lists, bold/italic/code spans, and hyperlinks cleanly.
- Automatically extracts embedded images (`word/media/*`), runs **PP-OCRv6_medium** on them, and injects their text inline as `> **[Image OCR: ...]**`.

### One-Click Exports
- **Clipboard:** `Copy MD`, `Copy Rich`, and `Copy Text`
- **Files:** Export natively to **`.md`**, **`.docx`**, **`.html`**, and **`.txt`**

---

## 🏗 Architecture

```text
Marrow (C++20 + Qt6.8)
├── Main Menu Split-Launcher ─── Keyboard shortcuts (1 / 2 / 3), auto-routing drop strip, Marrow cursor trail
├── Native Document Parsers
│   ├── PdfRenderer ──────────── Windows.Data.Pdf (WinRT, dedicated MTA thread)
│   └── DocxConverter ────────── Qt6 QZipReader + QXmlStreamReader + inline image extraction
├── In-Process OCR Engine
│   └── OcrEngine (ONNX C++) ─── PP-OCRv6_medium_det + PP-OCRv6_medium_rec (50+ languages, zero Python)
└── Layout & Token Pipeline
    ├── LayoutAnalyzer ───────── Reading-order reconstruction & low-token GFM Markdown builder
    ├── TokenEstimator ───────── Real-time BPE token count & vision/XML savings telemetry
    └── DocumentExporter ─────── Native .md, .docx, .html, and .txt exporters
```

---

## 🎨 Marrow Design System

Marrow's interface and documentation follow a strict high-contrast 5-color system:

| Swatch | Role | Hex | Usage |
| :---: | :--- | :---: | :--- |
| ![Ink](https://img.shields.io/badge/-%20-1D1D1D?style=flat-square) | **Ink** | `#1D1D1D` | Primary text, dark surfaces, high-contrast badges |
| ![Lime](https://img.shields.io/badge/-%20-C1FF72?style=flat-square) | **Lime** | `#C1FF72` | Primary CTAs (`Ink on Lime`, 14.3:1 AAA) & token savings highlights (`Lime on Ink`) |
| ![Lagoon](https://img.shields.io/badge/-%20-0097B2?style=flat-square) | **Lagoon** | `#0097B2` | Brand gradient start, active accents, interactive highlights |
| ![Spring](https://img.shields.io/badge/-%20-7ED957?style=flat-square) | **Spring** | `#7ED957` | Brand gradient mid-tone & fluid cursor trail |
| ![Leaf](https://img.shields.io/badge/-%20-52BE23?style=flat-square) | **Leaf** | `#52BE23` | Brand gradient anchor & completion indicators |

---

## 🛠 Build from Source (Windows)

### Prerequisites
- **Visual Studio 2022** (Desktop development with C++ / MSVC x64) + Windows 10/11 SDK
- **CMake 3.21+**
- **Qt 6.8+** (`msvc2022_64`, with `Qt6::CorePrivate` for `QZipReader`)
- **Windows 10/11 SDK** *(includes `makeappx.exe` & `signtool.exe` for MSIX packaging)*

### Build & Run
```powershell
# 1. Build native C++20 Qt6 + ONNX Runtime executable and deploy DLLs
powershell -ExecutionPolicy Bypass -File .\build.ps1

# 2. Launch Marrow
.\build\Marrow.exe
```

### Build the Windows MSIX Package
```powershell
# Compiles Marrow.exe, stages Qt6 + ONNX Runtime + PP-OCRv6 models, and builds dist\Marrow_2.0.0.0_x64.msix
powershell -ExecutionPolicy Bypass -File .\package_msix.ps1
```

---

## 📄 License

Distributed under the **Apache License 2.0**. See [LICENSE](LICENSE) for full details.
