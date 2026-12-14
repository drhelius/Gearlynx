      ____                 _
    / ___| ___  __ _ _ __| |_   _ _ __ __  __
   | |  _ / _ \/ _` | '__| | | | | '_ \\ \/ /
   | |_| |  __/ (_| | |  | | |_| | | | |>  <
    \____|\___|\__,_|_|  |_|\__, |_| |_/_/\_\
                            |___/

-----------------------------------------------------
Instructions and tips at:
https://github.com/drhelius/Gearlynx
-----------------------------------------------------
Gearlynx is an accurate cross-platform Atari Lynx emulator with an embedded MCP server for debugging and tooling.
Created by Nacho Sánchez. Follow me on X: https://x.com/drhelius
-----------------------------------------------------
Features:
    - Accurate emulation of the commercial Atari Lynx catalog, homebrew and demos.
    - Selectable Lynx I and Lynx II emulation.
    - ROM support for LNX, LYX, O and ZIP formats.
    - Accurate audio with configurable low-pass filtering and VGM recording.
    - Internal ROM database, BANK1 and AUDIN bank switching, EEPROM, EEPROM/NVRAM saves, GameDrive and ElCheapoSD cartridge APIs.
    - Save states with preview and rewind, and run-ahead.
    - Full debugger with self-modifying-code-aware disassembly, breakpoints, symbols, memory search, Suzy and Mikey inspection, audio, UART, cartridge and video tools.
    - MCP server for AI-assisted debugging and hardware inspection.
    - Standalone builds for Windows, Linux, BSD and macOS, plus libretro support.
    - Portable mode, programmable shader chains, command-line loading, drag and drop, and modern controller support.
-----------------------------------------------------
Licensing:
    - Gearlynx code — Copyright 2024-2026 Nacho Sánchez — GPL-3.0+

Third-party software and assets
-------------------------------

Emulation, audio and media
    - miniz — Rich Geldreich, Tenacious Software LLC, RAD Game Tools, Valve Software and Martin Raiber — MIT and Unlicense

The EPYX decryption routine is based on Wookie’s research on Lynx encryption.

Desktop, libretro and iOS
    - libretro API header — 2010–2024 The RetroArch team — MIT
    - SDL3 — 1997–2026 Sam Lantinga and contributors — zlib
    - SDL Game Controller DB — 1997–2025 Sam Lantinga and contributors — zlib
    - Dear ImGui — 2014–2026 Omar Cornut — MIT
    - UTF-8 decoder in Dear ImGui — Christopher Wellons — Public domain
    - Kanji lists in Dear ImGui — Agency for Cultural Affairs and Ministry of Justice, Japan — CC BY 4.0
    - ImPlot — 2020–2024 Evan Pezent and 2025–2026 Breno Cunha Queiroz — MIT
    - glad OpenGL loader — David Herberth, glad contributors and The Khronos Group — (WTFPL or CC0-1.0) and Apache-2.0
    - ImGui OpenGL loader (gl3w) — gl3w contributors and The Khronos Group — Public domain and MIT
    - stb_image_write and ImGui stb headers — Sean Barrett and contributors — MIT or public domain
    - mINI — 2018 Danijel Durakovic — MIT
    - nlohmann/json — 2013–2025 Niels Lohmann, 2008–2009 Björn Hoehrmann and 2009 Florian Loitsch — MIT
    - Hedley in nlohmann/json — 2016–2021 Evan Nemerson — CC0-1.0
    - Abseil in nlohmann/json — 2018 The Abseil Authors — Apache-2.0
    - Recipes sample code in the iOS app — 2021 Apple Inc. — MIT

Fonts and shaders
    - Roboto Medium and Material Icons — 2011 and 2018 Google Inc. — Apache-2.0
    - IconFontCppHeaders — 2017 Juliette Foucaut and Doug Binks — zlib
    - ProggyClean and ProggyForever — Tristan Grimmer and Disco Hello — MIT
    - LCD 3x — Gigaherz — Public domain
    - LCD Grid v2 — cgwg and libretro contributors — No license stated in the upstream file
    - zfast LCD — 2017 Greg Hogan (SoltanGris42) — GPL-2.0+
    - MMPX (via mGBA) and MMPX Enhanced — 2020 Morgan McGuire and Mara Gagiu, with adaptations by hunterk and CrashGG — MIT
    - Sharp Bilinear — rsn8887 and TheMaister — Public domain

Test tools
    - RSJp-cpp JSON parser — 2018 Subhrajit Bhattacharya — GPL-3.0+

A plus sign after a license version means “or later.” For source files and license notices, see
https://github.com/drhelius/Gearlynx/blob/main/THIRD_PARTY.md
