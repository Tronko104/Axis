# Contributing to Axis

Thanks for considering a contribution. Bug reports, documentation improvements and focused pull requests are welcome.

## Before opening an issue

- Check existing issues and pull requests for duplicates.
- Use the latest compatible Axis release where possible.
- Include the Geometry Dash version, Geode version, operating system, device architecture and Axis version.
- Provide clear reproduction steps, expected behaviour and actual behaviour.
- Attach relevant logs or screenshots, but remove account identifiers, personal data and secrets first.

## Pull requests

1. Fork the repository and create a focused branch from `main`.
2. Keep changes scoped to one fix or feature where practical.
3. Preserve existing behaviour on other supported platforms. Shared gameplay logic may be used by both desktop and mobile interfaces.
4. Follow the existing C++ style and use the project's C++20/Geode SDK conventions.
5. Update user-facing documentation and translations when behaviour or settings change.
6. Build the targets affected by your change when you have the required toolchains. State exactly which builds and runtime tests you performed; do not describe untested platforms as verified.
7. Open a pull request with a concise summary, motivation, test results and any known limitations.

## Local build

See the [README build instructions](README.md#building-from-source). The required SDK and toolchain versions must match the project's configuration.

## Development notes

- Avoid committing generated build directories, local IDE settings, credentials or personal configuration files.
- Do not add dependencies without explaining why they are needed.
- For changes affecting gameplay logic, consider both Windows and Android behaviour.
- Keep changes compatible with the supported Geometry Dash and Geode versions unless the pull request explicitly updates those requirements.