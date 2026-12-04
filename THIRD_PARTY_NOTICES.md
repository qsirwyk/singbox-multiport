# Third-party notices

This project is licensed under the GNU General Public License v3.0 (see `LICENSE`).
It includes or bundles the following third-party components.

## Bundled in the portable release (not in this repository)

| Component | License | Source |
| --- | --- | --- |
| sing-box (`sing-box.exe`) | GPL-3.0-or-later | https://github.com/SagerNet/sing-box |
| libcronet (`libcronet.dll`, shipped with sing-box) | BSD-3-Clause (Chromium) | https://github.com/SagerNet/cronet-go |

The portable exe embeds the unmodified official Windows release of sing-box. The exact version is
listed in each GitHub Release, and its source code is available at the sing-box tag of the same version.

This project is an unofficial third-party GUI and is not affiliated with or endorsed by SagerNet or the
sing-box project.

## Included in this repository

| Component | License | Location |
| --- | --- | --- |
| Dear ImGui 1.93.0 | MIT | `third_party/imgui/` (see `LICENSE.txt`) |
| QR Code generator library (Project Nayuki) | MIT | `third_party/qrcodegen/` (license in file headers) |
| Go Mono for Powerline font | BSD-3-Clause | embedded in `src/embedded_fonts.cpp` |
| Country flag icons (Flagpedia) | Public domain | `src/country_flags.png`, https://flagpedia.net/download/icons |

### Go fonts license

```
Copyright (c) 2016 Bigelow & Holmes Inc.. All rights reserved.

Distribution of this font is governed by the following license. If you do not
agree to this license, including the disclaimer, do not distribute or modify
this font.

Redistribution and use in source and binary forms, with or without
modification, are permitted provided that the following conditions are met:

    * Redistributions of source code must retain the above copyright notice,
      this list of conditions and the following disclaimer.

    * Redistributions in binary form must reproduce the above copyright notice,
      this list of conditions and the following disclaimer in the documentation
      and/or other materials provided with the distribution.

    * Neither the name of Google Inc. nor the names of its contributors may be
      used to endorse or promote products derived from this software without
      specific prior written permission.

DISCLAIMER: THIS SOFTWARE IS PROVIDED BY THE COPYRIGHT HOLDERS AND CONTRIBUTORS
"AS IS" AND ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO,
THE IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
ARE DISCLAIMED. IN NO EVENT SHALL THE COPYRIGHT OWNER OR CONTRIBUTORS BE LIABLE
FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS OR
SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION) HOWEVER
CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT LIABILITY,
OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY OUT OF THE USE
OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
```
