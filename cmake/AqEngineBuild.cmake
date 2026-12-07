# ============================================================================
#  aqEngine のビルド定義の本体(エンジンのルートとゲームのルートの両方から include する)
#
#  呼び出し側が先に済ませておくこと:
#    - project(<名前> LANGUAGES C CXX)
#    - AQ_ENGINE_DIR  … エンジンのルート(このファイルの 1 つ上)
#    - AQ_GAME_DIR    … (任意)ゲームのディレクトリ。GameLogic / Game ターゲットを
#                        定義する CMakeLists.txt を持つこと。未設定ならエンジン単体のビルド
#                        (Sample と Tools を作る)
#  設計: 設計書/リポジトリ分離設計.md §4.2
# ============================================================================

# Objective-C++(.mm)は Mac のみ。Platform/Mac・HID/Mac・Sound/CoreAudio で使う。
if(APPLE)
	enable_language(OBJCXX)
endif()

list(APPEND CMAKE_MODULE_PATH "${AQ_ENGINE_DIR}/cmake")
include(AqCommon)


# ----------------------------------------------------------------------------
#  構成(Debug / Release)
#
#  vcxproj には DebugXbox / ReleaseXbox(UWP)もあるが、UWP は vcxproj 専用の
#  経路なので CMake では扱わない(設計書 §0「UWP は CMake では扱わない」)。
# ----------------------------------------------------------------------------
if(CMAKE_CONFIGURATION_TYPES)
	set(CMAKE_CONFIGURATION_TYPES "Debug;Release" CACHE STRING "対応する構成" FORCE)
elseif(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE "Debug" CACHE STRING "構成 (Debug / Release)" FORCE)
endif()

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)


# ----------------------------------------------------------------------------
#  グラフィックス API の選択
#
#  MSBuild 側のプロパティ AqGraphicsApi(aqEngine/GraphicsApi.props)と同じ意味・
#  同じ既定値。ENGINE_GRAPHICS_<API> の定義と API 別ライブラリのリンクを決める。
# ----------------------------------------------------------------------------
set(AQ_GRAPHICS_API "D3D12" CACHE STRING "グラフィックス API (D3D11 / D3D12 / Vulkan / Metal)")
set_property(CACHE AQ_GRAPHICS_API PROPERTY STRINGS "D3D11" "D3D12" "Vulkan" "Metal")

if(NOT AQ_GRAPHICS_API MATCHES "^(D3D11|D3D12|Vulkan|Metal)$")
	message(FATAL_ERROR "AQ_GRAPHICS_API は D3D11 / D3D12 / Vulkan / Metal のいずれかを指定してください (現在: ${AQ_GRAPHICS_API})")
endif()

if(NOT WIN32 AND AQ_GRAPHICS_API MATCHES "^D3D")
	message(FATAL_ERROR "Windows 以外では AQ_GRAPHICS_API=Vulkan / Metal のみ指定できます (現在: ${AQ_GRAPHICS_API})")
endif()

# APPLE は iOS でも真になるので、この条件式のままで iOS も許可される。
if(AQ_GRAPHICS_API STREQUAL "Metal" AND NOT APPLE)
	message(FATAL_ERROR "AQ_GRAPHICS_API=Metal は Apple プラットフォーム(macOS / iOS)専用です")
endif()

if(ANDROID AND NOT AQ_GRAPHICS_API STREQUAL "Vulkan")
	message(FATAL_ERROR "Android では AQ_GRAPHICS_API=Vulkan のみ指定できます (現在: ${AQ_GRAPHICS_API})")
endif()

if(IOS AND NOT AQ_GRAPHICS_API STREQUAL "Metal")
	message(FATAL_ERROR "iOS では AQ_GRAPHICS_API=Metal のみ指定できます (現在: ${AQ_GRAPHICS_API})")
endif()


# ----------------------------------------------------------------------------
#  NDK のパスに空白が入っていないことの確認(Android のみ)
#
#  空白入りのパスだと Ninja ジェネレータがコンパイラを 8.3 短縮名
#  (CLANG_~1.EXE)で呼ぶ。clang は argv[0] を見て「C ドライバか C++ ドライバか」
#  を決めるため、短縮名では clang++ と判定できず C としてリンクし、
#  **libc++ をリンクしないまま** std::/__cxa_* が未定義エラーになる。
#  コンパイルは通ってリンクだけが失敗するので原因が分かりにくい。ここで止める。
#
#  対処: 空白を含まないパスへ NDK を置くか、ジャンクションを張って
#  ANDROID_NDK_HOME をそちらへ向ける(手順は Tools/SetupCMake/README.md)。
# ----------------------------------------------------------------------------
if(ANDROID AND CMAKE_CXX_COMPILER MATCHES " ")
	message(FATAL_ERROR
		"NDK のパスに空白が含まれています: ${CMAKE_CXX_COMPILER}\n"
		"Ninja が 8.3 短縮名でコンパイラを呼ぶため、libc++ がリンクされず "
		"std:: / __cxa_* が未定義になります。空白を含まないパスを "
		"ANDROID_NDK_HOME に指定してください (Tools/SetupCMake/README.md 参照)。")
endif()

message(STATUS "aqEngine: AQ_GRAPHICS_API = ${AQ_GRAPHICS_API}")


# ----------------------------------------------------------------------------
#  エディタ構成(設計書/エディタ/E10_Macのエディタ.md E10a)
#
#  ON のツリーは**エディタ専用**になる(aqEngine へ AQ_EDITOR=1 を足し、Game は
#  静的ライブラリ GameLogic、実行ファイルは Editor。Sample と Tools は作らない)。
#  Windows のエディタは VS の Editor_Debug / Editor_Release で作るので対象外。
#  OFF のときの生成物は従来と同じ。
# ----------------------------------------------------------------------------
option(AQ_BUILD_EDITOR "エディタ構成でビルドする (macOS + Metal のみ)" OFF)
if(AQ_BUILD_EDITOR)
	if(NOT APPLE OR IOS OR NOT AQ_GRAPHICS_API STREQUAL "Metal")
		message(FATAL_ERROR "AQ_BUILD_EDITOR=ON は macOS(iOS 以外)かつ AQ_GRAPHICS_API=Metal のときだけ指定できます (現在: AQ_GRAPHICS_API=${AQ_GRAPHICS_API})")
	endif()
	if(NOT AQ_GAME_DIR)
		message(FATAL_ERROR "AQ_BUILD_EDITOR=ON には AQ_GAME_DIR(GameLogic ターゲットを持つゲームのディレクトリ)が必要です。エンジン単体ではエディタを作れません")
	endif()
	message(STATUS "aqEngine: エディタ構成 (AQ_BUILD_EDITOR=ON)")
endif()


# ----------------------------------------------------------------------------
#  Vulkan SDK の解決
#
#  AQ_GRAPHICS_API=Vulkan のときだけ環境変数 VULKAN_SDK を要求する。それ以外の
#  構成ではこの分岐に入らないので、SDK 未導入の環境でも configure は成功する。
#  解決結果 AQ_VULKAN_SDK は aqEngine(ヘッダ/ライブラリ)と Game(実行時 DLL の
#  コピー)の双方から参照するため、ルートで一度だけ決める。
# ----------------------------------------------------------------------------
#  Metal 構成も SDK を要求する。描画には使わないが、シェーダのビルド経路
#  (.fx -> dxc -> .spv -> spirv-cross -> .metal) がどちらも SDK 同梱のツールのため
#  (設計書/MetalBackend設計.md §9.1)。
#  Android は例外で SDK を要求しない。NDK の sysroot が Vulkan ヘッダと
#  libvulkan.so の両方を持ち、シェーダは事前生成した .spv を読むだけなので
#  dxc も要らない(.spv の生成はデスクトップ側で行う)。
#
#  解決したパスはキャッシュ(AQ_VULKAN_SDK_ROOT)へ覚えておき、環境変数が無いときは
#  そちらを使う。**Xcode はターミナルの環境を引き継がない**ため、ソースの追加・削除で
#  ZERO_CHECK が CMake を再実行すると、ここで止まって ⌘B が
#  「PhaseScriptExecution failed with a nonzero exit code」になるのを防ぐ。
set(AQ_VULKAN_SDK "")
if((AQ_GRAPHICS_API STREQUAL "Vulkan" AND NOT ANDROID) OR AQ_GRAPHICS_API STREQUAL "Metal")
	if(DEFINED ENV{VULKAN_SDK})
		file(TO_CMAKE_PATH "$ENV{VULKAN_SDK}" AQ_VULKAN_SDK)
		set(AQ_VULKAN_SDK_ROOT "${AQ_VULKAN_SDK}" CACHE PATH "Vulkan SDK のルート(環境変数 VULKAN_SDK が無いときに使う)" FORCE)
	elseif(AQ_VULKAN_SDK_ROOT AND IS_DIRECTORY "${AQ_VULKAN_SDK_ROOT}")
		set(AQ_VULKAN_SDK "${AQ_VULKAN_SDK_ROOT}")
	else()
		message(FATAL_ERROR "AQ_GRAPHICS_API=${AQ_GRAPHICS_API} には環境変数 VULKAN_SDK が必要です (dxc / spirv-cross の入手元)")
	endif()
	message(STATUS "aqEngine: VULKAN_SDK = ${AQ_VULKAN_SDK}")
endif()


# ----------------------------------------------------------------------------
#  MSVC ランタイムライブラリ
#
#  既存 vcxproj に合わせる(Debug = /MTd、Release = /MD)。ThirdParty の
#  prebuilt Bullet(lib/Debug は /MTd ビルド)と CRT を一致させるために必要。
#  CMP0091(3.15 以降)が NEW のため、この変数で一括指定できる。
# ----------------------------------------------------------------------------
if(MSVC)
	set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>$<$<NOT:$<CONFIG:Debug>>:DLL>")
endif()


# ----------------------------------------------------------------------------
#  出力先
#
#  既存 MSBuild の出力(<root>/x64/<Config>)とは別の場所へ出す。同じ場所へ
#  出すと vcxproj ビルドの成果物を上書きしてしまうため。
# ----------------------------------------------------------------------------
set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>")
set(CMAKE_LIBRARY_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib/$<CONFIG>")
set(CMAKE_ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib/$<CONFIG>")


# ----------------------------------------------------------------------------
#  サブディレクトリ(依存順)
# ----------------------------------------------------------------------------
add_subdirectory("${AQ_ENGINE_DIR}/ThirdParty" ThirdParty)
add_subdirectory("${AQ_ENGINE_DIR}/aqEngine" aqEngine)
# ゲーム(GameLogic / Game ターゲットを定義する)。ゲーム側のルートが AQ_GAME_DIR を渡す。
# 以降の add_dependencies / VS_STARTUP_PROJECT より前に取り込む(ターゲットが先に要る)。
if(AQ_GAME_DIR)
	add_subdirectory("${AQ_GAME_DIR}" Game)
endif()
if(AQ_BUILD_EDITOR)
	# エディタ構成: Game は静的ライブラリ GameLogic になり、実行ファイルは Editor。
	# Sample と Tools は AQ_EDITOR=1 では意味が無いので作らない。
	add_subdirectory("${AQ_ENGINE_DIR}/Editor" Editor)
elseif(NOT AQ_GAME_DIR)
	# エンジン単体のビルド(ゲームが無い)。最小サンプル(新規プロジェクトの雛形)。
	# iOS / Android では作らない
	# (エントリを Windows / macOS の 2 本しか持たないため。設計書/使いやすさ改善設計.md P3-B)。
	if(NOT IOS AND NOT ANDROID)
		add_subdirectory("${AQ_ENGINE_DIR}/Sample" Sample)
	endif()

	# 開発用ツール(CMake 専用。vcxproj は用意しない)
	# Android / iOS では実行ファイルを端末上で直接叩けないため配線しない
	# (iOS では .app にまとめられてしまい、ビルド時間だけが増える)。
	if(NOT ANDROID AND NOT IOS)
		add_subdirectory("${AQ_ENGINE_DIR}/Tools/MixerTest" Tools/MixerTest)
		add_subdirectory("${AQ_ENGINE_DIR}/Tools/ReflectionTest" Tools/ReflectionTest)
		add_subdirectory("${AQ_ENGINE_DIR}/Tools/ECSGroupTest" Tools/ECSGroupTest)
	endif()
endif()

# ----------------------------------------------------------------------------
#  ビルド時 SPIR-V 生成(設計書 Mac移植設計.md §4)
#
#  Mac は実行時 DXC 経路を持たないので .spv の事前生成が必須。
#  Windows Vulkan 構成では「.spv あり/なし」の比較検証に使う。
#  dxc は Vulkan SDK 同梱のため、SDK を要求しない構成(既定の D3D12 等)では
#  配線しない(compile_spv.cmake は dxc が無いと FATAL_ERROR で止まるため)。
# ----------------------------------------------------------------------------
#  Android も実行時 DXC を持たないが、dxc 自体が Vulkan SDK 同梱で NDK には
#  無いため、ビルド時生成はここでは配線しない。デスクトップ側で生成した
#  aqEngine/Assets/Shader/spv を APK へ同梱する(設計書/Android移植設計.md)。
if(AQ_GRAPHICS_API STREQUAL "Vulkan" AND NOT ANDROID)
	include(${AQ_ENGINE_DIR}/Tools/ShaderCompile/compile_spv.cmake)
	aq_add_compile_spv_target(aqCompileSpv)
	if(TARGET Game)
		add_dependencies(Game aqCompileSpv)
	endif()
endif()

# ----------------------------------------------------------------------------
#  ビルド時 MSL 生成(設計書 MetalBackend設計.md §9.1)
#
#  Metal には実行時 HLSL コンパイル経路が無いので、.fx -> dxc -> .spv ->
#  spirv-cross -> .metal をビルド時に通す。実行時にコンパイルするのは MSL のほう
#  (MetalShader が newLibraryWithSource: で行う)。
#  dxc / spirv-cross はどちらも Vulkan SDK 同梱の **ホスト側ツール**なので、
#  iOS ターゲットでもそのまま動く。Metal 構成では VULKAN_SDK を要求している
#  (上の AQ_VULKAN_SDK の解決を参照)。
#  シフトが Vulkan と違うので、出力先も aqEngine/Assets/Shader/msl と別にしてある。
#
#  iOS では spirv-cross に --msl-ios を渡した **iOS 版 MSL** が要る
#  (設計書 iOS移植設計.md §4.2)。macOS 版とは方言が違う別物なので、
#  出力先も aqEngine/Assets/Shader/msl-ios と分かれる。
#  生成するのは **どちらか一方だけ**にする。iOS ビルドで macOS 版を作っても
#  使わないぶんビルド時間が延びるだけで、逆も同じ。よって
#  ターゲットは aqCompileMsl 1 つのままで、AQ_MSL_IOS で中身を切り替える。
# ----------------------------------------------------------------------------
if(AQ_GRAPHICS_API STREQUAL "Metal")
	include(${AQ_ENGINE_DIR}/Tools/ShaderCompile/compile_msl.cmake)
	if(IOS)
		set(AQ_MSL_IOS ON)
		# **iOS は .metallib まで焼く**(設計書 iOS移植設計.md §4.6)。実機では
		# newLibraryWithSource: が SIGBUS で即死するので事前ビルドが必須。
		# .metallib は SDK ごとに別物(実機とシミュレータで GPU も ABI も違う)なので、
		# どちらを焼くかを CMAKE_OSX_SYSROOT から決めて渡す。実行時にどちらを読むかは
		# TARGET_OS_SIMULATOR で判定する(MetalCommon.h の METALLIB_SDK_DIR_NAME)。
		# **両者は一対一で対応している。片方だけ変えないこと。**
		# CMAKE_OSX_SYSROOT は短縮名 ("iphoneos") のことも SDK の絶対パス
		# ("..../iPhoneOS.sdk") のこともあるので、小文字化してから判定する。
		# "iPhoneSimulator.sdk" は小文字化しても "iphoneos" を含まないので取り違えない。
		string(TOLOWER "${CMAKE_OSX_SYSROOT}" aqMslSysroot)
		if(aqMslSysroot MATCHES "iphoneos")
			set(AQ_MSL_IOS_SDK "iphoneos")
		else()
			set(AQ_MSL_IOS_SDK "iphonesimulator")
		endif()
	endif()
	aq_add_compile_msl_target(aqCompileMsl)
	if(AQ_BUILD_EDITOR)
		# エディタ構成には Game の実行ファイルが無い(GameLogic は静的ライブラリ)ので Editor にぶら下げる
		add_dependencies(Editor aqCompileMsl)
	elseif(TARGET Game)
		add_dependencies(Game aqCompileMsl)
	endif()
endif()

# VS 生成時のスタートアッププロジェクト
if(CMAKE_GENERATOR MATCHES "Visual Studio")
	if(TARGET Game)
		set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT Game)
	elseif(TARGET Sample)
		set_property(DIRECTORY PROPERTY VS_STARTUP_PROJECT Sample)
	endif()
endif()
