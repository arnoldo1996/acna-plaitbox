# Third-party notices

ACNA PLAITBOX incorporates the following third-party software. All copyright notices and licence
texts are retained in the source tree.

## Mutable Instruments Plaits (DSP subset)

* Upstream: <https://github.com/pichenettes/eurorack> (`plaits/` directory)
* Copyright 2016 Emilie Gillet / Mutable Instruments
* Licence: MIT
* Vendored path: `third_party/eurorack/plaits/`
* Included: `dsp/` (engines, oscillators, speech, physical modelling, FM, FX), `resources.cc`,
  `resources.h`, `resources/` (lookup tables, SysEx banks), `user_data.h`
* Excluded: STM32 firmware, drivers, bootloader, hardware design files, UI
* Local modifications: see `third_party/eurorack/ACNA_MODIFICATIONS.md`

## stmlib

* Upstream: <https://github.com/pichenettes/stmlib>
* Copyright 2012 Emilie Gillet
* Licence: MIT
* Vendored path: `third_party/eurorack/stmlib/`
* Included: `stmlib.h`, `dsp/`, `utils/` (portable DSP utilities)
* Excluded: the nested `third_party/STM/CMSIS` vendor headers, which are only required for
  bare-metal builds. They are not used by, and not distributed with, this repository.

## MIT licence text

```
Copyright (c) 2012-2021 Emilie Gillet.

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in
all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
THE SOFTWARE.
```

## Trademarks

"Mutable Instruments" and "Plaits" are trademarks of their respective owner. ACNA PLAITBOX is an
independent product, powered in part by adapted Plaits synthesis technology. It is not affiliated
with, endorsed by, or an official product of Mutable Instruments.
