# ============================================================================
#  aqEngine(エンジン単体のビルド。Sample と Tools を作る)
#
#  ビルド定義の本体は cmake/AqEngineBuild.cmake。ゲームのリポジトリは、自分のルートの
#  CMakeLists.txt から同じファイルを include する(設計書/リポジトリ分離設計.md §4.2)。
#
#  生成例:
#    cmake --preset windows-vs2026      … VS プロジェクトを生成
#    cmake --preset windows-clang-cl    … Ninja + clang-cl 構成を生成
#    cmake --preset macos-ninja         … Mac
#  導入手順とハマりどころは Tools/SetupCMake/README.md を参照。
# ============================================================================
cmake_minimum_required(VERSION 3.21)

project(aqEngine LANGUAGES C CXX)

set(AQ_ENGINE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
include("${AQ_ENGINE_DIR}/cmake/AqEngineBuild.cmake")
