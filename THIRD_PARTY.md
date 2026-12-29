# Third-Party Software and Attribution

This project is distributed under the **GNU Affero General Public License v3.0 (AGPL-3.0)** (see [LICENSE](LICENSE)).

## Runtime Frameworks & SDKs

### 1. JUCE 8.0.9 (AGPL-3.0)
- **Source**: `https://github.com/juce-framework/JUCE/tree/8.0.9`
- **License**: GNU Affero General Public License v3.0 (`AGPL-3.0`).
- **Bundled Sub-Libraries in JUCE**:
  - **Steinberg VST3 SDK** — Used under **GNU General Public License v3.0 (`GPL-3.0`)** (compatible with AGPL-3.0 pursuant to GPL-3.0 Section 13). *VST is a registered trademark of Steinberg Media Technologies GmbH.*
  - **Apple AudioUnit SDK** — Apache License 2.0 (`Apache-2.0`).
  - **LV2 SDK** — ISC License.
  - **Independent JPEG Group (`jpglib`)** — This software is based in part on the work of the Independent JPEG Group.
  - **zlib / libpng** — zlib License.
  - **FLAC / Ogg Vorbis** — BSD-3-Clause License (Copyright (C) Xiph.Org Foundation).
  - **HarfBuzz** — Old MIT License; **SheenBidi** — Apache License 2.0.

### 2. CLAP & `clap-juce-extensions` (MIT License)
- **Sources**: `https://github.com/free-audio/clap-juce-extensions` and `https://github.com/free-audio/clap`

```text
Copyright (c) 2019-2024 Paul Walker and clap-juce-extensions contributors
Copyright (c) 2014-2024 Alexandre Bique and CLAP contributors

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.
```

### 3. Shared Suite Headers (`MPL-2.0`, Secondary-Licensed Under `AGPL-3.0`)
- Files under `src/suite/` (including `src/suite/SectionZoom.h`, `Copyright (C) 2026 swtdr34mz`) carry `SPDX-License-Identifier: MPL-2.0` and are combined into this Larger Work under **AGPL-3.0** pursuant to **Mozilla Public License 2.0 Section 3.3** (`https://mozilla.org/MPL/2.0/`).

### 4. Bundled Fonts (SIL Open Font License 1.1)
- **Archivo** (`fonts/OFL-Archivo.txt`), **JetBrains Mono** (`fonts/OFL-JetBrainsMono.txt`), and **Jost** (`fonts/OFL-Jost.txt`) — Licensed under the SIL Open Font License 1.1.
