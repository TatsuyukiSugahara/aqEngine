# ----------------------------------------------------------------------------
#  ECSGroupTest — ECS グループ制御(設計書/ECSグループ制御設計.md)の検査ツール
#
#  画面も Engine も作らず、EntityContext だけで ForeachActive / ForeachVisible・時限・
#  System の停止を試す。全部通れば終了コード 0。
#
#  CMake 専用。vcxproj は用意していない。
# ----------------------------------------------------------------------------
add_executable(ECSGroupTest "${CMAKE_CURRENT_SOURCE_DIR}/Main.cpp")

target_link_libraries(ECSGroupTest PRIVATE aqEngine)

target_include_directories(ECSGroupTest PRIVATE
	"${AQ_ENGINE_DIR}/aqEngine"
	"${AQ_ENGINE_DIR}")

# AQ_PLATFORM_* は aqEngine が PUBLIC で伝播させるので再指定は不要。
aq_apply_common_compile_options(ECSGroupTest)

set_target_properties(ECSGroupTest PROPERTIES FOLDER "Tools")
