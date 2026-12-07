# Developer Getting Started Guide

The LED Video Wall project is divided into four major components:
- [LEDVW Server](#ledvw-server)
- [Microcontroller Client](#microcontroller-client)
- [Web Server](#web-server)
- [Web Client](#web-client)

## LEDVW Server

### Features
- Maintains a virtual canvas that can be configured via a YAML file and updated in real-time with commands sent to a Unix socket located at `/tmp/ledvw-cmd-<wall-name>`
- Supports images, carousels (slideshows), videos, RTMP live streams, web browsers, and text elements
- Physical wall layout configuration is described in a YAML file provided at server start-up
	- Specifies the location of each LED matrix on the virtual canvas, MCU client MAC addresses, GPIO pins, system framerate, image encoding, etc.
- Encodes and sends frames to appropriate microcontrollers for each portion of the canvas

### Local Installation

The server can be built on Linux and macOS (Apple silicon or Intel). If you are using Windows, install and use [WSL](https://learn.microsoft.com/en-us/windows/wsl/install) for development work.

#### 1. Install dependencies

##### Ubuntu/Debian

```bash
sudo apt install -y git \
                    build-essential \
                    cmake \
                    pkg-config \
                    libopencv-dev \
                    libfreetype6-dev \
                    librtmp-dev \
                    libreadline-dev
```

Note: Verify that your C++ compiler supports C++20 by running `g++ --version`. If it is lower than version 16, install the `g++-16` package and use that compiler instead.

##### macOS

Install Apple's command line tools, which include the compiler and Git:

```bash
xcode-select --install
```

Then install the remaining dependencies with [Homebrew](https://brew.sh):

```bash
brew install cmake pkgconf opencv freetype ffmpeg rtmpdump readline
```

#### 2. Navigate to the `server` directory

#### 3. Configure the CMake project.

```bash
cmake -S . -B build/
```

Be patient. This step may take a few minutes to download a few large third-party libraries. You will not need to re-configure after this unless you make changes to the CMake project or add/remove source files.

<details>
	<summary>Advanced Options</summary>
	<ul>
		<li>Add `-DCMAKE_BUILD_TYPE=Release` for release optimizations</li>
		<li>To disable tests from being built add `-DBUILD_TESTS=OFF</li>
		<li>To disable the command tester program from being built add `-DBUILD_CMD_TESTER=OFF`</li>
	</ul>
</details>

#### 4. Compile the program

```bash
cmake --build build/
```

The first time you compile will take a few minutes to build all the third-party libraries and source files for the project. Subsequent builds will only re-compile modified source files and re-link the program.

The resulting server program executable will be located at `build/led-wall-server`

On macOS, CEF requires the server to run from an app bundle, so the actual program is inside `build/led-wall-server.app`. `build/led-wall-server` is a small script that launches it, so the commands in this guide are the same on both platforms. Don't move the script away from the app bundle.

### Running the Server

Start the server like so:
```bash
./build/led-wall-server <matrix-config-file>
```

See the `matrix-configs` folder for matrix layout configuration files.

The following command-line arguments are also supported:
- `--canvas-config=<file>` : Specify a canvas config YAML file to load at start-up (see `canvas-configs` folder for examples).
- `--prod` : When present, the video wall preview window is not shown.
- `--interactive` : Show a command prompt for interacting with the canvas.
- `--rtmp-tls-cert` and `--rtmp-tls-key` : Enable RTMP TLS with a cert and key file.

##### CEF Permissions Issue (Linux only)

If you see the following error on start up:
```
The SUID sandbox helper binary was found, but is not configured correctly. Rather than run without sandboxing I'm aborting now. You need to make sure that /path/to/LED-Video-Wall/server/build/_deps/cef-src/Release/chrome-sandbox is owned by root and has mode 4755.
```

Modify the permissions of the `chrome-sandbox` program so that it gets run as root
```bash
# Owner is root
chown root ./build/_deps/cef-src/Release/chrome-sandbox

# All users can execute. SUID bit makes it execute as owner (root)
chmod 4755 ./build/_deps/cef-src/Release/chrome-sandbox
```

Or use the `scripts/configure-cef-sandbox.bash` script.

### Unit Testing

[GoogleTest](https://google.github.io/googletest/primer.html) is used for unit testing. Unit test code is located in the `tests/` directory.

To run tests:
- Compile the server (see above).
    - Make sure that the `BUILD_TESTS` configuration option set to `ON` (default).
- Run the tests with `./build/led-wall-server-tests`
  - Some tests will write images/files to disk that you can manually inspect at `./build/test-output`

## Microcontroller Client

### Features
- Lightweight software that runs on each ESP32 microcontroller
- First, connects to check-in server, then connects to LEDVW server with TCP socket
- Receives encoded images from the server and decodes them to RGB, then sets the matrix LEDs
- Gracefully handles network disruptions and reconnects automatically

### Installation

On Windows, do this in [WSL](https://learn.microsoft.com/en-us/windows/wsl/install).
#### 1. Install Dependencies
Required:
* [`idf.py`](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/get-started/index.html#installation) (Tested with `v6.0`)

Optional:
* [`idf-eclipse-plugin`](https://github.com/espressif/idf-eclipse-plugin/blob/master/README.md) (Eclipse)
* [`vscode-esp-idf-extension`](https://github.com/espressif/vscode-esp-idf-extension/blob/master/README.md) (VS Code)
* [`clangd`](https://clangd.llvm.org/installation) (LSP)
* [`clang-format`](https://clang.llvm.org/docs/ClangFormat.html) (Formatter)
* [`espflash`](https://github.com/esp-rs/espflash) (Alternative to `esptool.py`)
* [`WSL-install`](https://learn.microsoft.com/en-us/windows/wsl/install) (WSL)

#### 2. For Developers using WSL
You need to attach the ESP32 to the WSL

*[`USPID`](https://learn.microsoft.com/en-us/windows/wsl/connect-usb) Install USBIPD on WSL

The following commands must be done in Administrator Mode in PowerShell

Find and copy the bus ID of the ESP32 through:
```PowerShell
usbipd list
```
Using this bus ID share the ESP32:
```PowerShell
usbipd bind --busid <bus ID>
```
To attach the ESP32:
```PowerShell
usbipd attach --wsl --busid <bus ID>
```
*[`Attaching USB Device to WSL`](https://learn.microsoft.com/en-us/windows/wsl/connect-usb) For more information

#### 3. Configure "wifi_credentials.hpp"

There should be a separate header file, "wifi_credentials.hpp", that defines

preprocessor constants, WIFI_SSID and WIFI_PASSWORD, that are used by the

clients to connect to wifi.

!!! THE CREDENTIALS FILE MUST NOT BE ADDDED TO GIT/SOURCE CONTROL !!!

Here is an example of what "wifi_credentials.hpp" should look like:

```
#ifndef CREDENTIALS_HPP
#define CREDENTIALS_HPP
#define WIFI_SSID ""
#define WIFI_PASSWORD ""
#endif
```
WIFI_SSID and WIFIF_PASSWORD will be provided to you

#### 4. Load the Environment
Before running any commands, be sure to load the environment via:
```bash
$ . $HOME/esp/esp-idf/export.sh
```

#### 5. Build
```bash
$ idf.py build
```

### Flashing & Monitoring
To flash the built program to the connected microcontroller:
```bash
$ idf.py flash
```

To monitor the logs program logs:
```bash
$ idf.py monitor
```
To quit the logs press `Ctrl+]`

Tip: idf.py allows you to combine commands like so:
```bash
$ idf.py build flash monitor
```

## Web Server
### Features
- Provides a web API for controlling video walls
- Websocket support for live-editing
- Starts and keep track of multiple instances of the LEDVW server. Sends each server commands over its associated Unix socket.

### Local Installation

On Windows, do this in [WSL](https://learn.microsoft.com/en-us/windows/wsl/install).
#### 1. Build the LEDVW server
The web server launches the LEDVW server program, so [build it](#ledvw-server) first.

#### 2. Install Go
See `go.mod` for the required version.
- macOS: `brew install go`
- Ubuntu/Debian: `sudo apt install golang-go`

#### 3. Navigate to the `web/web-server` directory
#### 4. Download Dependencies
```
go mod download
```

#### 5. Create the `.env` file
The web server is configured with environment variables, which it reads from a file named `.env` in the directory you run it from. Start from the example file:
```bash
cp .env.example .env
```

Then fill in each path. This example uses the files in this repository:
```bash
LEDVW_SERVER_EXE_PATH=/path/to/LED-Video-Wall/server/build/led-wall-server
LEDVW_LOGS_DIR=/path/to/LED-Video-Wall/web/web-server/logs
LEDVW_MATRIX_CONFIGS_DIR=/path/to/LED-Video-Wall/server/matrix-configs
LEDVW_USER_CANVAS_CONFIGS_DIR=/path/to/LED-Video-Wall/server/canvas-configs
LEDVW_USER_RESOURCE_UPLOADS_DIR=/path/to/LED-Video-Wall/server/images
LEDVW_FONTS_DIR=/path/to/LED-Video-Wall/server/ttf
```

| Variable | Required | Description |
| --- | --- | --- |
| `LEDVW_SERVER_EXE_PATH` | Yes | The LEDVW server executable. |
| `LEDVW_LOGS_DIR` | Yes | Where LEDVW servers save their log files. Created if it does not exist. |
| `LEDVW_MATRIX_CONFIGS_DIR` | Yes | Contains a [matrix config](Matrix%20Configuration%20Format.md) file for each video wall. A wall's name is its file name without `.yaml`. |
| `LEDVW_USER_CANVAS_CONFIGS_DIR` | Yes | Where [canvas configs](Canvas%20Configuration%20Format.md) are loaded from and saved to. |
| `LEDVW_USER_RESOURCE_UPLOADS_DIR` | Yes | Where images and other canvas resources are loaded from. Uploaded images are saved here. |
| `LEDVW_FONTS_DIR` | Yes | Contains the `.ttf` fonts available to text elements. |
| `LEDVW_DISABLE_GPU` | No | Set to `1` to render web browser elements without the GPU. |
| `LEDVW_DEBUG` | No | Set to `1` to show the video wall preview window. |

### Running the Server
Run the web server from the `web/web-server` directory so that it finds `.env`:
```
go run .
```

Or build, then run it:
```
go build
```

```
./LEDVW_WebServer
```

## Web Client

### Features
- Provides a user-friendly GUI for controlling video walls.
- Communicates with the web server to control the video walls 

### Local Installation

On Windows, do this in [WSL](https://learn.microsoft.com/en-us/windows/wsl/install).

#### 1. Navigate to the `web/LED-Wall-Website` directory
#### 2. Install Node Version Manager

```bash
wget -qO- https://raw.githubusercontent.com/nvm-sh/nvm/v0.40.4/install.sh | bash
```

Refresh your path:
```
source ~/.bashrc
```
#### 3. Install Node
```
nvm install --lts
```

#### 4. Install Dependencies
```
npm i
```
If there are problems try
```
npm audit fix
```

#### 5. Run the development server
```
npm run dev
```
Visit the URL printed in the terminal
