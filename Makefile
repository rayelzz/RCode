# RCode — convenience wrapper around CMake and the scripts in tools/ and tests/.
# `make help` lists the targets. Everything real lives in CMakeLists.txt and the scripts.

JOBS        ?= 8
BUILD       ?= build-dev/debug
RELEASE_DIR := build-release
CMAKE       ?= cmake
ASAN        ?= ON
FUZZ_SECS   ?= 60
# make dev DATA=/tmp/ycode-dev   runs with a separate data dir (default: ~/.rcode-dev)
DATA        ?=
ARGS        ?=

APP := $(RELEASE_DIR)/dist/RCode.app

.DEFAULT_GOAL := build
.PHONY: help configure build app dev run unit test check hooks pixel fuzz fuzz-replay cross \
        release package dmg linux windows win open-release dist clean clean-release distclean

help: ## List the targets
	@grep -E '^[a-zA-Z_-]+:.*## ' $(MAKEFILE_LIST) | awk -F':.*## ' '{printf "  \033[36m%-14s\033[0m %s\n", $$1, $$2}'
	@echo ""
	@echo "  Variables: JOBS=$(JOBS) BUILD=$(BUILD) ASAN=$(ASAN) FUZZ_SECS=$(FUZZ_SECS) DATA=<dir> ARGS=<args>"

# ---- development (Debug, ASan/UBSan) ----

$(BUILD)/CMakeCache.txt:
	$(CMAKE) -S . -B $(BUILD) -DRCODE_CHANNEL=dev -DCMAKE_BUILD_TYPE=Debug -DYCODE_ASAN=$(ASAN)

configure: ## Configure the Debug build (re-run cmake)
	$(CMAKE) -S . -B $(BUILD) -DRCODE_CHANNEL=dev -DCMAKE_BUILD_TYPE=Debug -DYCODE_ASAN=$(ASAN)

build: $(BUILD)/CMakeCache.txt ## Build Debug + ASan (ycode, ycode_unit, pixdiff)
	$(CMAKE) --build $(BUILD) -j$(JOBS)

.PHONY: c99-app c99-dmg c99-check
c99-app: app
c99-dmg: dmg

c99-check: app ## 验证 DEV 工具箱，双向流测试需要 Node、Python websockets，录屏文件检查需要 FFmpeg
	./build-dev/ycode_unit
	bash tools/check-deps.sh
	python3 tools/gen-i18n.py --check
	python3 tests/rcode-c99.py
	python3 tests/rcode-c99.py --translation
	python3 tests/rcode-c99.py --realtime
	bash tests/rcode-stream.sh
	bash tests/rcode-keys.sh
	bash tests/rcode-record.sh
	RCODE_TEST_APP="$(CURDIR)/build-dev/RCode DEV.app" python3 tests/rcode-providers.py

app: ## 构建并签名 RCode DEV 桌面应用，含工具箱和冬日模式
	tools/package-macos.sh --app

dev: app ## 启动 RCode DEV，DATA 可指定隔离的测试目录
	$(if $(DATA),RCODE_DATA_DIR="$(DATA)") "./build-dev/RCode DEV.app/Contents/MacOS/RCode DEV" $(ARGS)

run: dev ## Alias for dev

# ---- tests ----

unit: build ## Run the unit tests only
	./$(BUILD)/ycode_unit

test: build ## Unit tests + every self-test scenario against the mock agent (tests/run.sh; JOBS groups at a time)
	tests/run.sh $(CURDIR)/$(BUILD)/ycode

check: $(BUILD)/CMakeCache.txt ## The quick check (about a minute): unit tests, layers, generated tables, fuzz seeds, cross compile
	BUILD=$(CURDIR)/$(BUILD) tools/check.sh

hooks: ## Run `make check` before each git push (tools/hooks/pre-push into .git/hooks)
	cp tools/hooks/pre-push .git/hooks/pre-push && chmod +x .git/hooks/pre-push

pixel: build ## Pixel comparison with the Winc references (tests/pixel/run.sh)
	YCODE_BIN=$(CURDIR)/$(BUILD)/ycode PIXDIFF=$(CURDIR)/$(BUILD)/pixdiff tests/pixel/run.sh

fuzz: ## Fuzz every target for FUZZ_SECS seconds (needs Homebrew LLVM)
	tools/fuzz.sh $(FUZZ_SECS)

fuzz-replay: ## Replay the fuzz seed corpus only
	tools/fuzz.sh replay

cross: ## Compile-check Windows and Linux sources with Zig
	tools/check-cross.sh

# ---- release ----

release: ## 明确要求正式版时才使用
	tools/package-macos.sh --release

package: ## 打包 RCode DEV 工作台和远程组件
	tools/package-macos.sh --zip

.PHONY: install
install: package ## 安装 RCode DEV，保留现有数据
	tools/install-macos.sh

dmg: ## 生成 RCode DEV 桌面磁盘映像
	tools/package-macos.sh --app --dmg

linux: ## Linux .deb, .rpm, .tar.gz in build-linux-x64 (in Docker when not on Linux; ARCH=arm64 for ARM)
	tools/package-linux.sh $(if $(ARCH),--arch $(ARCH))

windows: ## Windows DEV NSIS installer and ZIP in build-dev/windows-x64-* (MinGW-w64 + makensis, or MSVC on Windows)
	tools/package-windows.sh

win: windows ## Alias for windows

open-release: release ## Build the release app and open it
	open $(APP)

dist: package ## 生成完整 DEV 压缩包

# ---- cleanup ----

clean: ## Clean the Debug build's outputs (keeps the CMake cache)
	-$(CMAKE) --build $(BUILD) --target clean

clean-release: ## Remove build-release
	rm -rf $(RELEASE_DIR)

distclean: ## Remove every build directory (build, build-release, build-release-win, build-fuzz)
	rm -rf $(BUILD) $(RELEASE_DIR) build-release-win build-fuzz
