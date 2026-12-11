# Contributing to Encodetron

Thank you for your interest in participating in and contributing to **Encodetron** (Fork of OBS Studio — made by **Ken**)! Whether you are reporting bugs, testing high-bit-depth encoding pipelines, suggesting new features, or submitting code, your help is welcome.

## Ways to Participate

- **Report Bugs & Issues:** Open an issue on [GitHub Issues](https://github.com) with your OS (Linux, Windows, or macOS), GPU/CPU hardware, encoder settings, and steps to reproduce the problem.
- **Test Releases & Features:** Test new builds across Linux (`.AppImage`), Windows, and macOS — especially 8-to-16-bit formats (`P010`–`P416`), `SDR Rec. 2020` / HDR color spaces, custom x264 quantization matrices, Enhanced Broadcasting, and AI Background Removal.
- **Suggest Improvements:** Share ideas for new encoding presets, studio tools, or workflow optimizations.
- **Join the Community:** Connect with other testers and contributors on our [Discord Server](https://discord.com).

## Submitting Pull Requests

1. **Fork & Branch:** Fork the [Encodetron repository](https://github.com) and create a dedicated feature or bugfix branch from `main`.
2. **Keep Changes Clean:**
   - Follow the repository's `.clang-format` / coding style.
   - Ensure your changes compile cleanly without compiler warnings across Linux, Windows, and macOS.
   - Preserve high-bit-depth (`RGBA16` / `RGBA32`, `P010`–`P416`), `SDR Rec. 2020` / HDR compatibility, and existing streaming safeguards.
3. **Test Your Build:** Verify your changes locally before opening a Pull Request.
4. **Open a Pull Request:** Describe what your change does, why it is useful, and which platforms you tested it on.

## License & Attribution

By contributing to **Encodetron**, you agree that your contributions will be licensed under the **GNU General Public License v2.0 or later (GPLv2+)**, in accordance with the project's `COPYING` file and upstream OBS Studio licensing.
