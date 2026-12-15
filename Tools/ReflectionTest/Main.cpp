// リフレクション(Reflect と型消去の serializePtr / deserializePtr)の検査ツール
// (設計書 エディタ全体設計.md 6.4 節「5. 検査ツール」。E6a / E6b)。
//
//   ReflectionTest --selftest [--assets <Game/Assets のパス>] [--dump <出力ファイル>]
//
// T1 往復 / T2 疎な JSON / T3 既存アセットのダンプ / T4 編集イベント / T5 属性 を行う。
// E4a で T6 編集ノードの往復 / T7 数値の書き出し を足した(7.8 節「9. 検査ツールの追加」)。
// E5a で T9 実行モード(System の選択と全モードでの Flush)を足した。T8 と同じく画面を作らず、System を登録して EntityContext::Update(mode) を回す。
// E4b で T8 生成と取り消し を足した。T8 だけは Engine(Create のみ)と EntityContext を作り、
// 遅延生成を FlushPendingCommands と LevelManager::Tick で動かす(画面・デバイス・System は作らない)。
// 画面もデバイスも作らない。実体は AlignedStorage(TypeInfo) で既定値のまま作り、
// ComponentMeta の型消去関数だけを通す。T4 / T5 は画面を持たない ImGui のコンテキストに
// 入力を合成して行う(ImGui の Visitor は AQ_DEBUG_IMGUI のときだけあるので Debug 構成のみ)。
// E7a で T10 構造操作(LevelEditModel のノードの挿入・取り外し・移動・名前・相対参照の判定)を足した。画面も Engine も作らない(Debug 構成のみ)。
// E7b で T11 値の操作(LevelEditModel のコンポーネントの値・追加・削除、参照ノードの解決と基準の付け替え)を足した。(a)〜(f)と(h)は画面も Engine も作らず TestData を読み、
// (g)(保存した Level を生成して実体の値を確かめる)は T8 と同じ Engine + EntityContext の環境で行う(Debug 構成のみ)。
// T6 と T7 のファイル往復も、編集ノード(PrefabEditNode)が AQ_DEBUG_IMGUI のときだけあるので Debug 構成のみ。
// E7 の後で T12 先頭コメントの保持(ExtractLeadingComments と、LevelEditModel の保存での書き戻し)を足した。(a) は全構成、(b) は Debug のみ。
// E8a で T13 Undo / Redo(Editor のコマンドの取り消しとやり直し、CommandHistory の列と保存の印)を足した。Editor の Commands/*.cpp と
// CommandHistory.cpp を直接コンパイルして使い、画面も Engine も作らない(Debug 構成のみ)。
// E8b で T14 ログの通知(aq::debug::SetLogListener と、Editor の ConsoleLog の行の分割・重要度・上限・複数スレッド)を足した。
// Editor の ConsoleLog.cpp を直接コンパイルして使い、画面も Engine も作らない(全構成)。
// E9a で T15 (a) アセットの一覧(Editor の AssetCatalog の ClassifyAsset と、TestData/T15_Assets の木の読み込み)を足した。
// Editor の AssetCatalog.cpp を直接コンパイルして使い、画面も Engine も作らない(全構成)。
// E9b で T15 (b) Prefab の作成(ファイル名の決定、参照パスの計算、ノードからの Prefab 作成、ReplaceWithReferenceCommand / CreateReferenceNodeCommand)を足した。
// Editor の PrefabAuthoring.cpp と Commands/NodeCommands.cpp を直接コンパイルして使う(Debug 構成のみ。Prefab の読み直しの間だけ Engine を Create する)。
// E11a で T16 (a) シーンビューの数学(Math/Bounds.h の IntersectRayAABB と、Camera の ScreenPointToRay / WorldToClip の往復)を足した。画面も Engine も作らない(全構成)。
// E11b で T16 (b) ノードとエンティティの対応表(LevelEditModel::FindPreviewEntities / FindEditIdOfEntity)を足した。T8 と同じ Engine + EntityContext の環境で行う(Debug 構成のみ)。
// E11c で T16 (c) ギズモ(Editor の GizmoMath の往復、Commands/CompositeCommand.cpp、Transform の無い実体ノードへの AddComponentCommand)を足した(Debug 構成のみ)。
// E13a で T18 (a) アセット GUID(IsAssetGuid、AssetManifest、ResourceManager のキーと JoinPath の GUID の解決、Editor の AssetDatabase)を足した。
// Editor の AssetDatabase.cpp を直接コンパイルして使う。一時フォルダで行い、Engine は Create だけする(全構成)。
// E13b で T18 (b)(remapAssetRefsPtr の全登録型、Editor の AssetMigration による Level / Prefab の参照の GUID への移行と逆変換での同値性、
// 先頭のコメントと改行の保持、BOM 付きの扱い)を足した。AssetMigration.cpp を全構成で直接コンパイルする(PrefabAuthoring の確認だけ Debug)。
// E13c で T18 (c)(Editor の AssetFileOps によるファイル操作と .meta、断る条件、.meta の失敗で元に戻す処理、参照の走査、
// 実行時のキャッシュを消す処理)を足した。AssetFileOps.cpp を全構成で直接コンパイルする。
// W1(UI波ゲージ設計.md §6)で T19 波ゲージ(UIWaveGaugeJson の ReadWaveGaugeFields / WriteWaveGaugeFields の既定・下限・往復と、
// KeyBoardType::Tab の値)を足した。UIDocumentLoader は UIContext(GPU)が要るので使わず、画面も Engine も作らない(全構成)。
#include "aq.h"
#include "ECS/ComponentRegistry.h"
#include "ECS/AlignedStorage.h"
#include "Level/LevelComponentRegistry.h"
#include "Level/LevelComponents.h"
#include "Level/LevelManager.h"
#include "Level/LevelRegistry.h"
#include "Level/LevelSerializer.h"
#include "Util/SimpleJson.h"
#include "ConsoleLog.h"                    // T14(Editor のソースを全構成で直接コンパイルする)
#include "AssetCatalog.h"                  // T15(Editor のソースを全構成で直接コンパイルする)
#include "AssetDatabase.h"                 // T18 (a)(Editor のソースを全構成で直接コンパイルする)
#include "AssetMigration.h"                // T18 (b)(Editor のソースを全構成で直接コンパイルする)
#include "AssetFileOps.h"                  // T18 (c)(Editor のソースを全構成で直接コンパイルする)
#include "ECS/AssetRefRemapVisitor.h"
#include "ECS/PrefabRegistry.h"
#include "ECS/PrefabSerializer.h"
#include "Resource/AssetManifest.h"
#include "Resource/ParticleLoader.h"
#include "Resource/ParticleSystemData.h"
#include "HID/IKeyboardBackend.h"          // T19 (c)
#include "UI/UIObject.h"                   // T19(kIsUIRenderComponent)
#include "UI/Component/UIWaveGaugeComponent.h"
#include "UI/Resource/UIWaveGaugeJson.h"
#ifdef AQ_DEBUG_IMGUI
#include "PrefabAuthoring.h"               // T15 (b)(Editor のソースを Debug だけ直接コンパイルする)
#include "ECS/PrefabSerializer.h"
#include "Level/LevelEditModel.h"
#include "ECS/PrefabEditor.h"
#include "ECS/PrefabEditNodeOps.h"
#include "ECS/ImGuiFieldVisitor.h"
#include "ECS/ImGuiEditEventVisitor.h"
#include <imgui/imgui.h>
#include <imgui/imgui_internal.h>   // T4 (7) で ImGuiContext::AnyIdHasBeenEditedThisFrame を直接立てる
#include "CommandHistory.h"                // T13(Editor のソースを Debug だけ直接コンパイルする)
#include "Commands/ComponentCommands.h"
#include "Commands/NodeCommands.h"
#include "Commands/CompositeCommand.h"     // T16 (c)(Editor のソースを Debug だけ直接コンパイルする)
#include "GizmoMath.h"                     // T16 (c)(Editor のヘッダだけ)
#include "OverrideEdit.h"                  // T17 (a)(Editor のソースを Debug だけ直接コンパイルする)
#include "Commands/OverrideCommands.h"
#include "PrefabApply.h"                   // T17 (c)(Editor のソースを Debug だけ直接コンパイルする)
#include "Component/HierarchicalTransformComponent.h"
#include "ECS/JsonFieldVisitor.h"
#endif

#include <array>
#include <atomic>
#include <cfloat>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>
#include <algorithm>


namespace
{
	using aq::ecs::AlignedStorage;
	using aq::ecs::ComponentMeta;
	using aq::ecs::ComponentRegistry;
	using aq::ecs::TypeInfo;
	using aq::util::JsonValue;

	/**
	 * 既知の失敗(エンジンの不具合。README の「既知の課題」)
	 *
	 * ここに名前がある試験は、失敗しても [XFAIL] として終了コードに数えない。
	 * 通ったら [XPASS] を出して終了コード 1 にする(直ったのに印を外し忘れないため)。
	 * 不具合を直したら、該当する行を消す。
	 * E6a の 5 件(設計書 6.4 節の例外 1・例外 3)は E6b で直したので、今は無い。
	 * E4a の前に控えた T6 / T7 の 18 件(override が増える・子の override が消える・数値が float に狭まる)は
	 * E4a で直したので外した(一覧は README の「既知の課題」)。
	 */
	static constexpr std::array<const char*, 0> KNOWN_FAILURES = {};

	/** クリップ付きの Animation を作るための JSON(AddAnimation はパスを控えるだけでロードしない) */
	static constexpr const char* ANIMATION_CLIP_JSON = "{\"clips\":[{\"name\":\"a\",\"path\":\"x.fbx\"}]}";

	/** Animation の型名 */
	static constexpr const char* ANIMATION_TYPE_NAME = "Animation";

	/** T6 / T7 の試験用データの場所(CMakeLists.txt がソースの位置を埋め込む) */
#ifdef REFLECTION_TEST_DATA_DIR
	static constexpr const char* TEST_DATA_DIR = REFLECTION_TEST_DATA_DIR;
#else
	static constexpr const char* TEST_DATA_DIR = "Tools/ReflectionTest/TestData";
#endif

	/** T15 の試験データのフォルダ名(TEST_DATA_DIR の下) */
	static constexpr const char* T15_ASSETS_DIR = "T15_Assets";


	/**
	 * 実行時オプション
	 */
	struct Options
	{
		bool        selfTest = false;
		std::string assetsPath;
		std::string dumpPath;
	};


	/**
	 * 試験結果の集計
	 */
	struct TestResults
	{
		uint32_t passCount  = 0;
		uint32_t failCount  = 0;
		uint32_t xfailCount = 0;
		uint32_t xpassCount = 0;
	};


	void PrintUsage()
	{
		std::printf(
			"ReflectionTest - リフレクション(Reflect / 型消去)の検査ツール\n"
			"\n"
			"  ReflectionTest --selftest [--assets <Game/Assets のパス>] [--dump <出力ファイル>]\n"
			"      T1 往復 / T2 疎な JSON を全登録型で試す。--assets を付けると\n"
			"      T3 既存アセットのダンプも行い、--dump のファイルへ書く。\n"
			"      Debug 構成(AQ_DEBUG_IMGUI)では T4 編集イベント / T5 属性 も画面無しの ImGui で試す。\n"
			"      T7 数値の書き出しを試す。Debug 構成では T6 編集ノードの往復(TestData と --assets)と\n"
			"      T7 のファイル往復も行う。\n"
			"      T8 Level の生成と取り消し(IsSpawned / Unload / LoadAsync の取り消し / Unregister)を試す。\n"
			"      Debug 構成ではプレビューの置き換え(LevelEditModel)も行う。\n"
			"      T9 実行モード(Edit / Play / Pause で動く System と、全モードでの Flush)を試す。\n"
			"      Debug 構成では T10 構造操作(LevelEditModel のノードの挿入・取り外し・移動・名前・相対参照の判定)も行う。\n"
			"      Debug 構成では T11 値の操作(LevelEditModel のコンポーネントの値・追加・削除、参照ノードの解決と基準の付け替え、保存した Level の生成)も行う。\n"
			"      Debug 構成では T13 Undo / Redo(Editor のコマンドの取り消しとやり直し、CommandHistory)も行う。\n"
			"      T14 ログの通知(SetLogListener、Editor の ConsoleLog の行の分割・重要度・上限・複数スレッド)を試す。\n"
			"      T15 (a) アセットの一覧(Editor の AssetCatalog の ClassifyAsset と、TestData/T15_Assets の木の読み込み)を試す。\\n"
			"      T16 (a) シーンビューの数学(IntersectRayAABB と、Camera の ScreenPointToRay / WorldToClip の往復)を試す。\n"
			"      Debug 構成では T16 (b) ノードとエンティティの対応表(プレビューの生成・参照ノードの部分木・ReleasePreview)と\n"
			"      T16 (c) ギズモ(GizmoMath の往復、CompositeCommand、Transform の追加の取り消し)も試す。\n"
			"      T18 (a) アセット GUID(IsAssetGuid、AssetManifest、GUID とパスの ResourceManager のキャッシュ、\n"
			"      JoinPath の GUID、Editor の AssetDatabase)を一時フォルダで試す。\n"
			"      T18 (b) remapAssetRefsPtr(全登録型)と、Editor の AssetMigration による参照の GUID への移行\n"
			"      (逆変換での同値性・先頭のコメントと改行・BOM 付き)を一時フォルダで試す。\n"
			"      T18 (c) Editor の AssetFileOps(フォルダ作成・名前の変更・移動・削除と .meta、断る条件、元に戻す処理、\n"
			"      参照の走査、Registry と ResourceManager のキャッシュを消す処理)を一時フォルダで試す。\n"
			"      T19 波ゲージ(UIWaveGaugeJson の既定・streakWidth の下限・書き出しと読み直しの往復、KeyBoardType::Tab の値)を試す。\n");
	}


	bool ParseArgs(const int argc, char** argv, Options& options)
	{
		for (int i = 1; i < argc; ++i) {
			const std::string arg     = argv[i];
			const bool        hasNext = (i + 1) < argc;

			if (arg == "--selftest") {
				options.selfTest = true;
			} else if (arg == "--assets" && hasNext) {
				options.assetsPath = argv[++i];
			} else if (arg == "--dump" && hasNext) {
				options.dumpPath = argv[++i];
			} else {
				std::fprintf(stderr, "不明な引数: %s\n", arg.c_str());
				return false;
			}
		}
		return true;
	}


	/** 型の表示名(typeName が無い型は displayName) */
	const char* NameOf(const ComponentMeta& meta)
	{
		return meta.typeName ? meta.typeName : meta.displayName;
	}


	bool IsKnownFailure(const std::string& testName)
	{
		for (const char* name : KNOWN_FAILURES) {
			if (testName == name) return true;
		}
		return false;
	}


	/** 1 試験の結果を 1 行で出し、集計する */
	void Report(TestResults& results, const std::string& testName, const bool passed, const std::string& detail)
	{
		const bool  known = IsKnownFailure(testName);
		const char* tag   = nullptr;
		if (passed) {
			tag = known ? "[XPASS]" : "[PASS]";
			if (known) {
				++results.xpassCount;
			} else {
				++results.passCount;
			}
		} else {
			tag = known ? "[XFAIL]" : "[FAIL]";
			if (known) {
				++results.xfailCount;
			} else {
				++results.failCount;
			}
		}

		if (detail.empty()) {
			std::printf("%s %s\n", tag, testName.c_str());
		} else {
			std::printf("%s %s — %s\n", tag, testName.c_str(), detail.c_str());
		}
	}


	/** JSON を 1 行の文字列にする(Stringify の改行と字下げを詰める。文字列中の改行はエスケープ済み) */
	std::string StringifyOneLine(const JsonValue& value)
	{
		const std::string text = aq::util::JsonSerializer::Stringify(value);
		std::string       out;
		out.reserve(text.size());
		for (size_t i = 0; i < text.size(); ++i) {
			if (text[i] != '\n') {
				out += text[i];
				continue;
			}
			while (i + 1 < text.size() && text[i + 1] == ' ') ++i;
		}
		return out;
	}


	/** 2 つの JSON が等しいか(数値は float に丸めて比べる) */
	bool JsonEquals(const JsonValue& a, const JsonValue& b)
	{
		if (a.IsNumber() && b.IsNumber()) return a.AsFloat() == b.AsFloat();
		if (a.IsNull() && b.IsNull()) return true;
		if (a.IsBool() && b.IsBool()) return a.AsBool() == b.AsBool();
		if (a.IsString() && b.IsString()) return a.AsString() == b.AsString();
		if (a.IsArray() && b.IsArray()) {
			if (a.Size() != b.Size()) return false;
			for (size_t i = 0; i < a.Size(); ++i) {
				if (!JsonEquals(a[i], b[i])) return false;
			}
			return true;
		}
		if (a.IsObject() && b.IsObject()) {
			const JsonValue::Object& objA = a.GetObject();
			const JsonValue::Object& objB = b.GetObject();
			if (objA.size() != objB.size()) return false;
			for (const auto& [key, value] : objA) {
				if (!b.Contains(key)) return false;
				if (!JsonEquals(value, b[key])) return false;
			}
			return true;
		}
		return false;
	}


	/** 違うキーの名前を並べる(失敗の詳細表示用) */
	std::string DiffKeys(const JsonValue& a, const JsonValue& b)
	{
		std::vector<std::string> keys;
		for (const auto& [key, value] : a.GetObject()) {
			if (!b.Contains(key) || !JsonEquals(value, b[key])) keys.push_back(key);
		}
		for (const auto& [key, value] : b.GetObject()) {
			if (!a.Contains(key)) keys.push_back(key);
		}
		std::sort(keys.begin(), keys.end());

		std::string out = "違うキー:";
		for (const std::string& key : keys) {
			out += " " + key;
		}
		return out;
	}


	/** 既定値の実体を作る。initJson が非 null なら、さらにそれを deserializePtr する */
	AlignedStorage MakeInstance(const TypeInfo& type, const ComponentMeta& meta, const JsonValue* initJson)
	{
		AlignedStorage storage(type);
		if (initJson) meta.deserializePtr(storage.Get(), *initJson);
		return storage;
	}


	JsonValue Serialize(const ComponentMeta& meta, const AlignedStorage& storage)
	{
		JsonValue out;
		meta.serializePtr(storage.Get(), out);
		return out;
	}


	/**
	 * 数値・真偽値・数値の配列のキーについて、変えた値を作る
	 *
	 * 数値は +1、真偽値は反転、配列は先頭の要素に +1。対象外(文字列 = パス、空配列、
	 * 数値でない要素を含む配列、オブジェクト)は false を返す。
	 */
	bool MakeChangedValue(const JsonValue& value, JsonValue& out)
	{
		if (value.IsNumber()) {
			out = JsonValue(static_cast<double>(value.AsFloat()) + 1.0);
			return true;
		}
		if (value.IsBool()) {
			out = JsonValue(!value.AsBool());
			return true;
		}
		if (value.IsArray() && value.Size() > 0) {
			for (const JsonValue& element : value.GetArray()) {
				if (!element.IsNumber()) return false;
			}
			out = JsonValue::MakeArray();
			for (size_t i = 0; i < value.Size(); ++i) {
				const double delta = (i == 0) ? 1.0 : 0.0;
				out.PushBack(JsonValue(static_cast<double>(value[i].AsFloat()) + delta));
			}
			return true;
		}
		return false;
	}


	/** T1 往復: 既定値 → serializePtr → 新しい実体へ deserializePtr → serializePtr が一致する */
	void RunRoundTrip(TestResults& results, const TypeInfo& type, const ComponentMeta& meta)
	{
		const std::string testName = std::string("T1 ") + NameOf(meta);

		AlignedStorage  source   = MakeInstance(type, meta, nullptr);
		const JsonValue first    = Serialize(meta, source);
		AlignedStorage  target   = MakeInstance(type, meta, &first);
		const JsonValue second   = Serialize(meta, target);

		const bool passed = JsonEquals(first, second);
		Report(results, testName, passed, passed ? std::string() : DiffKeys(first, second));
	}


	/**
	 * T2 疎な JSON(1 つの実体の種類について)
	 *
	 * @param label    試験名に使う型の表記(クリップ付き Animation を区別する)
	 * @param initJson 実体を作るときに入れる JSON(既定値のままなら nullptr)
	 * @param onlyKey  非 null なら、このキーだけを試す
	 */
	void RunSparse(TestResults& results, const TypeInfo& type, const ComponentMeta& meta,
	               const std::string& label, const JsonValue* initJson, const char* onlyKey)
	{
		const JsonValue baseline = Serialize(meta, MakeInstance(type, meta, initJson));

		// 空の JSON は何も変えない
		{
			AlignedStorage storage = MakeInstance(type, meta, initJson);
			meta.deserializePtr(storage.Get(), JsonValue::MakeObject());
			const JsonValue after  = Serialize(meta, storage);
			const bool      passed = JsonEquals(baseline, after);
			Report(results, "T2 " + label + " {}", passed, passed ? std::string() : DiffKeys(baseline, after));
		}

		// 各キーだけを変えた JSON は、そのキーだけを変える。キー順は決定的にする
		std::vector<std::string> keys;
		for (const auto& [key, value] : baseline.GetObject()) {
			keys.push_back(key);
		}
		std::sort(keys.begin(), keys.end());

		for (const std::string& key : keys) {
			if (onlyKey && key != onlyKey) continue;

			JsonValue changed;
			if (!MakeChangedValue(baseline[key], changed)) continue;

			JsonValue patch = JsonValue::MakeObject();
			patch.Set(key, changed);

			AlignedStorage storage = MakeInstance(type, meta, initJson);
			meta.deserializePtr(storage.Get(), patch);
			const JsonValue after = Serialize(meta, storage);

			// 期待値は基準の写しにそのキーだけを差し替えたもの
			JsonValue expected = baseline;
			expected.Set(key, changed);

			const bool passed = JsonEquals(expected, after);
			Report(results, "T2 " + label + " " + key, passed, passed ? std::string() : DiffKeys(expected, after));
		}
	}


	/** T1 / T2 を全登録型で回す */
	void RunTypeTests(TestResults& results)
	{
		const JsonValue animationClipJson = aq::util::JsonParser::ParseString(ANIMATION_CLIP_JSON);

		for (const auto& [type, meta] : ComponentRegistry::Get().GetAll()) {
			if (!meta.serializePtr || !meta.deserializePtr) {
				std::printf("        %s — serializePtr / deserializePtr が無いので T1 / T2 の対象外\n", NameOf(meta));
				continue;
			}

			RunRoundTrip(results, type, meta);
			RunSparse(results, type, meta, NameOf(meta), nullptr, nullptr);

			// Animation は既定値ではクリップが空で、clips を消す不具合を見逃すので、クリップ付きでも試す
			if (meta.typeName && std::string_view(meta.typeName) == ANIMATION_TYPE_NAME) {
				RunSparse(results, type, meta, "Animation(クリップ付き)", &animationClipJson, "playSpeed");
			}
		}
	}


	/**
	 * T3 の 1 行分
	 */
	struct DumpEntry
	{
		std::string jsonPath;
		std::string typeName;
		std::string result;
	};


	/** JSON 中の components オブジェクトを再帰で探し、各コンポーネントを書き出し直した結果を集める */
	void CollectComponents(const JsonValue& node, const std::string& jsonPath, std::vector<DumpEntry>& out)
	{
		if (node.IsArray()) {
			for (size_t i = 0; i < node.Size(); ++i) {
				CollectComponents(node[i], jsonPath + "[" + std::to_string(i) + "]", out);
			}
			return;
		}
		if (!node.IsObject()) return;

		std::vector<std::string> keys;
		for (const auto& [key, value] : node.GetObject()) {
			keys.push_back(key);
		}
		std::sort(keys.begin(), keys.end());

		for (const std::string& key : keys) {
			const JsonValue&  child     = node[key];
			const std::string childPath = jsonPath.empty() ? key : jsonPath + "." + key;

			if (key == "components" && child.IsObject()) {
				std::vector<std::string> typeNames;
				for (const auto& [typeName, value] : child.GetObject()) {
					typeNames.push_back(typeName);
				}
				std::sort(typeNames.begin(), typeNames.end());

				for (const std::string& typeName : typeNames) {
					DumpEntry entry;
					entry.jsonPath = childPath;
					entry.typeName = typeName;

					const ComponentRegistry& registry = ComponentRegistry::Get();
					const ComponentMeta*     meta     = registry.Find(typeName);
					if (!meta) {
						entry.result = "(未登録)";
					} else if (!meta->serializePtr || !meta->deserializePtr) {
						entry.result = "(serializePtr なし)";
					} else {
						AlignedStorage storage(registry.TypeOf(typeName));
						meta->deserializePtr(storage.Get(), child[typeName]);
						entry.result = StringifyOneLine(Serialize(*meta, storage));
					}
					out.push_back(std::move(entry));
				}
			}

			CollectComponents(child, childPath, out);
		}
	}


	/** T3 既存アセット: 全 *.prefab.json / *.level.json のコンポーネントを書き出し直して --dump へ書く */
	void RunAssetDump(TestResults& results, const Options& options)
	{
		namespace fs = std::filesystem;

		std::error_code   ec;
		const fs::path    root = fs::absolute(fs::path(options.assetsPath), ec);
		if (ec || !fs::is_directory(root, ec)) {
			Report(results, "T3 既存アセット", false, "--assets がディレクトリではない: " + options.assetsPath);
			return;
		}

		// ファイル順を決定的にするため、相対パスでソートする
		std::vector<std::string> relativePaths;
		for (const fs::directory_entry& entry : fs::recursive_directory_iterator(root, ec)) {
			if (!entry.is_regular_file()) continue;
			const std::string fileName = entry.path().filename().string();
			const bool isPrefab = fileName.size() > 12 && fileName.ends_with(".prefab.json");
			const bool isLevel  = fileName.size() > 11 && fileName.ends_with(".level.json");
			if (!isPrefab && !isLevel) continue;
			relativePaths.push_back(fs::relative(entry.path(), root).generic_string());
		}
		std::sort(relativePaths.begin(), relativePaths.end());

		std::string                lines;
		std::vector<std::string>   parseErrors;
		size_t                     componentCount = 0;
		for (const std::string& relativePath : relativePaths) {
			const std::string fullPath = (root / relativePath).string();
			const JsonValue   json     = aq::util::JsonParser::ParseFile(fullPath.c_str());
			if (json.IsNull()) {
				parseErrors.push_back(relativePath);
				continue;
			}

			std::vector<DumpEntry> entries;
			CollectComponents(json, std::string(), entries);
			componentCount += entries.size();
			for (const DumpEntry& entry : entries) {
				lines += relativePath + "\t" + entry.jsonPath + "\t" + entry.typeName + "\t" + entry.result + "\n";
			}
		}

		std::printf("        T3: ファイル %zu 件、コンポーネント %zu 件\n", relativePaths.size(), componentCount);

		if (!options.dumpPath.empty()) {
			std::ofstream ofs(options.dumpPath, std::ios::binary | std::ios::trunc);
			ofs << lines;
			if (!ofs.good()) {
				Report(results, "T3 既存アセット", false, "--dump に書けない: " + options.dumpPath);
				return;
			}
		}

		std::string detail;
		for (const std::string& path : parseErrors) {
			detail += (detail.empty() ? "JSON として読めない:" : "") + std::string(" ") + path;
		}
		Report(results, "T3 既存アセット", parseErrors.empty(), detail);
	}


	/** 2 つの JSON が構造で等しいか(キーの順序は無視、キーの有無も一致、数値は double で完全一致。11.4 節) */
	bool JsonEqualsExact(const JsonValue& a, const JsonValue& b)
	{
		if (a.IsNumber() && b.IsNumber()) return a.AsDouble() == b.AsDouble();
		if (a.IsNull() && b.IsNull()) return true;
		if (a.IsBool() && b.IsBool()) return a.AsBool() == b.AsBool();
		if (a.IsString() && b.IsString()) return a.AsString() == b.AsString();
		if (a.IsArray() && b.IsArray()) {
			if (a.Size() != b.Size()) return false;
			for (size_t i = 0; i < a.Size(); ++i) {
				if (!JsonEqualsExact(a[i], b[i])) return false;
			}
			return true;
		}
		if (a.IsObject() && b.IsObject()) {
			const JsonValue::Object& objA = a.GetObject();
			const JsonValue::Object& objB = b.GetObject();
			if (objA.size() != objB.size()) return false;
			for (const auto& [key, value] : objA) {
				if (!b.Contains(key)) return false;
				if (!JsonEqualsExact(value, b[key])) return false;
			}
			return true;
		}
		return false;
	}


	/**
	 * T7 の Stringify の 1 件
	 */
	struct NumberCase
	{
		/** 試験名に使う表記 */
		const char* label;
		/** 読み込む JSON の数値の文字列(nullptr なら floatValue を double に広げた値を使う) */
		const char* inputText;
		float       floatValue;
		/** 期待する書き出しの表記 */
		const char* expected;
		/** true = 読み直して double として一致、false = float として一致 */
		bool        compareAsDouble;
	};


	/**
	 * T7 の表記の期待値(7.8 節「1. 数値」の 3 分岐)
	 *
	 * 2^53 と 2^53 + 1(double では 2^53 に丸まる)は「整数で絶対値が 2^53 未満」に当たらず、
	 * float に狭めても同じ値なので float の最短表現になる。double としては変わるので float として比べる。
	 * -0.0 は整数の分岐で "0" になる(double の == では 0.0 と等しい)。
	 */
	static constexpr std::array<NumberCase, 10> NUMBER_CASES = { {
		{ "0.1f",             nullptr,              0.1f, "0.1",          false },
		{ "1234567.5",        "1234567.5",          0.0f, "1234567.5",    true  },
		{ "16777217",         "16777217",           0.0f, "16777217",     true  },
		{ "2147483647",       "2147483647",         0.0f, "2147483647",   true  },
		{ "-2147483648",      "-2147483648",        0.0f, "-2147483648",  true  },
		{ "9007199254740992", "9007199254740992",   0.0f, "9.007199e+15", false },
		{ "9007199254740993", "9007199254740993",   0.0f, "9.007199e+15", false },
		{ "1e20",             "1e20",               0.0f, "1e+20",        true  },
		{ "1e-05",            "1e-05",              0.0f, "1e-05",        true  },
		{ "-0.0",             "-0.0",               0.0f, "0",            true  },
	} };


	/** T7 数値(表記): Stringify の表記と、読み直した値が一致する */
	void RunNumberFormatTests(TestResults& results)
	{
		for (const NumberCase& numberCase : NUMBER_CASES) {
			const JsonValue   value   = numberCase.inputText
				? aq::util::JsonParser::ParseString(numberCase.inputText)
				: JsonValue(static_cast<double>(numberCase.floatValue));
			const std::string text    = aq::util::JsonSerializer::Stringify(value);
			const JsonValue   reread  = aq::util::JsonParser::ParseString(text);

			const bool sameText  = text == numberCase.expected;
			const bool sameValue = numberCase.compareAsDouble
				? reread.AsDouble() == value.AsDouble()
				: reread.AsFloat() == value.AsFloat();

			char detail[160];
			std::snprintf(detail, sizeof(detail), "表記 \"%s\"(期待 \"%s\")、読み直し %.17g(元 %.17g、%s で比較)",
				text.c_str(), numberCase.expected, reread.AsDouble(), value.AsDouble(),
				numberCase.compareAsDouble ? "double" : "float");
			const bool passed = sameText && sameValue;
			Report(results, std::string("T7 Stringify ") + numberCase.label, passed, passed ? std::string() : detail);
		}
	}


#ifdef AQ_DEBUG_IMGUI
	using aq::ecs::PrefabEditComponent;
	using aq::ecs::PrefabEditNode;

	/** T6 の (a)〜(g) の編集試験に使う Level と、その中の参照ノードの名前(外側の name) */
	static constexpr const char* OVERRIDE_TEST_LEVEL = "T6_Overrides.level.json";
	static constexpr const char* OVERRIDE_TEST_NODE  = "RefFull";
	/** T7 のファイル往復に使う Level と、その中のノードの名前 */
	static constexpr const char* NUMBER_TEST_LEVEL   = "T7_Numbers.level.json";
	static constexpr const char* NUMBER_FLOAT_NODE   = "Precise";
	static constexpr const char* NUMBER_DOUBLE_NODE  = "RefDouble";
	/** T7 で書き出す一時ファイルの名前(一時ディレクトリに置き、読み直したら消す) */
	static constexpr const char* NUMBER_TEMP_FILE    = "ReflectionTest_T7_Numbers.level.json";
	/** T17 の試験データのファイル名の先頭(TEST_DATA_DIR の下。T6 の往復の件数を変えないよう、T6 の走査から外す) */
	static constexpr const char* T17_FILE_PREFIX     = "T17_";


	/** ディレクトリ以下の *.prefab.json / *.level.json の相対パス(名前順) */
	std::vector<std::string> ListPrefabAndLevelFiles(const std::filesystem::path& root)
	{
		namespace fs = std::filesystem;

		std::vector<std::string> relativePaths;
		std::error_code          ec;
		for (fs::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
			const fs::directory_entry& entry = *it;
			// T15 の試験データ(中身が空に近い木)は T6 の往復の対象にしない
			if (entry.is_directory() && entry.path().filename() == T15_ASSETS_DIR) {
				it.disable_recursion_pending();
				continue;
			}
			if (!entry.is_regular_file()) continue;
			const std::string fileName = entry.path().filename().string();
			// T17 の試験データ(名前を変えた参照ノード・登録されていない型)は T17 (a) で試す。T6 の件数を変えないよう外す
			if (fileName.starts_with(T17_FILE_PREFIX)) continue;
			const bool isPrefab = fileName.size() > 12 && fileName.ends_with(".prefab.json");
			const bool isLevel  = fileName.size() > 11 && fileName.ends_with(".level.json");
			if (!isPrefab && !isLevel) continue;
			relativePaths.push_back(fs::relative(entry.path(), root).generic_string());
		}
		std::sort(relativePaths.begin(), relativePaths.end());
		return relativePaths;
	}


	bool IsReferenceNode(const JsonValue& node)
	{
		return node.Contains("prefab") && node["prefab"].IsString();
	}


	/** 参照ノードの overrides(無ければ空のオブジェクト) */
	const JsonValue& OverridesOf(const JsonValue& node)
	{
		static const JsonValue EMPTY_OBJECT = JsonValue::MakeObject();
		const JsonValue& overrides = node["overrides"];
		return overrides.IsObject() ? overrides : EMPTY_OBJECT;
	}


	/** ノードの実行時の名前(参照ノードは overrides.name を優先する。PrefabSerializer の ApplyPatch と同じ) */
	std::string EffectiveName(const JsonValue& node)
	{
		if (IsReferenceNode(node)) {
			const JsonValue& overrides = OverridesOf(node);
			if (overrides.Contains("name") && overrides["name"].IsString()) return overrides["name"].AsString();
		}
		return node.Contains("name") ? node["name"].AsString() : std::string();
	}


	/**
	 * 実体ノードのコンポーネントを比べられる形にする(11.4 節)
	 *
	 * 既定値の実体へ deserializePtr してから serializePtr する(省略されたフィールドは既定値で埋まる)。
	 * 型消去の関数が無い型(未登録を含む)は、元の値のまま残す(書き出しで消えたら不一致になる)。
	 */
	JsonValue CanonicalComponents(const JsonValue& components)
	{
		const ComponentRegistry& registry = ComponentRegistry::Get();
		JsonValue out = JsonValue::MakeObject();
		for (const auto& [typeName, value] : components.GetObject()) {
			const ComponentMeta* meta = registry.Find(typeName);
			if (!meta || !meta->serializePtr || !meta->deserializePtr) {
				out.Set(typeName, value);
				continue;
			}
			AlignedStorage storage(registry.TypeOf(typeName));
			meta->deserializePtr(storage.Get(), value);
			out.Set(typeName, Serialize(*meta, storage));
		}
		return out;
	}


	/**
	 * 元のノードと書き出したノードを 11.4 節の規則で比べる
	 *
	 * 参照ノード: prefab のパスと overrides の生 JSON を構造で比べる(キーの有無も一致、数値は double で完全一致)。
	 * 実体ノード: コンポーネントを既定値で構築して比べ、子の順序と数を再帰で比べる。
	 * ノード名は実行時の名前(参照ノードは overrides.name 優先)で比べる。
	 */
	bool CompareNode(const JsonValue& original, const JsonValue& written, const std::string& path, std::string& why)
	{
		const std::string where = path.empty() ? std::string("(ノード)") : path;

		if (EffectiveName(original) != EffectiveName(written)) {
			why = where + " の名前: \"" + EffectiveName(original) + "\" → \"" + EffectiveName(written) + "\"";
			return false;
		}

		const bool isReference = IsReferenceNode(original);
		if (isReference != IsReferenceNode(written)) {
			why = where + " の参照ノードかどうかが変わった";
			return false;
		}

		if (isReference) {
			if (original["prefab"].AsString() != written["prefab"].AsString()) {
				why = where + " の prefab: \"" + original["prefab"].AsString() + "\" → \"" + written["prefab"].AsString() + "\"";
				return false;
			}
			if (!JsonEqualsExact(OverridesOf(original), OverridesOf(written))) {
				why = where + " の overrides: 元 " + StringifyOneLine(OverridesOf(original))
				    + " / 書き出し " + StringifyOneLine(OverridesOf(written));
				return false;
			}
			return true;
		}

		const JsonValue& originalComponents = original["components"];
		const JsonValue& writtenComponents  = written["components"];
		const JsonValue  canonicalOriginal  = CanonicalComponents(originalComponents);
		const JsonValue  canonicalWritten   = CanonicalComponents(writtenComponents);
		if (!JsonEqualsExact(canonicalOriginal, canonicalWritten)) {
			why = where + " の components: 元 " + StringifyOneLine(canonicalOriginal)
			    + " / 書き出し " + StringifyOneLine(canonicalWritten);
			return false;
		}

		const JsonValue& originalChildren = original["children"];
		const JsonValue& writtenChildren  = written["children"];
		if (originalChildren.Size() != writtenChildren.Size()) {
			why = where + " の子の数: " + std::to_string(originalChildren.Size()) + " → " + std::to_string(writtenChildren.Size());
			return false;
		}
		for (size_t i = 0; i < originalChildren.Size(); ++i) {
			const std::string childPath = where + ".children[" + std::to_string(i) + "]";
			if (!CompareNode(originalChildren[i], writtenChildren[i], childPath, why)) return false;
		}
		return true;
	}


	/** ノード 1 つを編集ノードへ読み込んで書き出し、元と比べる */
	void RunNodeRoundTrip(TestResults& results, const std::string& testName, const JsonValue& source)
	{
		const std::unique_ptr<PrefabEditNode> node    = aq::ecs::PrefabNodeFromJson(source);
		const JsonValue                       written = aq::ecs::PrefabNodeToJson(*node);
		std::string why;
		const bool passed = CompareNode(source, written, std::string(), why);
		Report(results, testName, passed, why);
	}


	/** 1 ファイルのノード単位の往復(Level は entities の各ノード、Prefab はルート) */
	void RunNodeRoundTripFile(TestResults& results, const std::string& label, const std::string& fullPath)
	{
		const JsonValue json = aq::util::JsonParser::ParseFile(fullPath.c_str());
		if (!json.IsObject()) {
			Report(results, "T6 " + label, false, "JSON として読めない: " + fullPath);
			return;
		}

		const bool isLevel = label.ends_with(".level.json");
		if (!isLevel) {
			RunNodeRoundTrip(results, "T6 " + label + " ルート", json);
			return;
		}

		const JsonValue& entities = json["entities"];
		for (size_t i = 0; i < entities.Size(); ++i) {
			RunNodeRoundTrip(results, "T6 " + label + " entities[" + std::to_string(i) + "]", entities[i]);
		}
	}


	/** ディレクトリ以下の全 *.prefab.json / *.level.json でノード単位の往復を行う */
	void RunNodeRoundTripDirectory(TestResults& results, const std::string& labelPrefix, const std::string& directory)
	{
		namespace fs = std::filesystem;

		std::error_code ec;
		const fs::path  root = fs::absolute(fs::path(directory), ec);
		if (ec || !fs::is_directory(root, ec)) {
			Report(results, "T6 " + labelPrefix, false, "ディレクトリではない: " + directory);
			return;
		}
		for (const std::string& relativePath : ListPrefabAndLevelFiles(root)) {
			RunNodeRoundTripFile(results, labelPrefix + "/" + relativePath, (root / relativePath).string());
		}
	}


	/** Level の entities から、外側の name が一致するノードを探す */
	const JsonValue* FindEntity(const JsonValue& level, const char* name)
	{
		const JsonValue& entities = level["entities"];
		for (size_t i = 0; i < entities.Size(); ++i) {
			if (entities[i]["name"].IsString() && entities[i]["name"].AsString() == name) return &entities[i];
		}
		return nullptr;
	}


	PrefabEditComponent* FindEditComponent(PrefabEditNode& node, const char* typeName)
	{
		const TypeInfo type = ComponentRegistry::Get().TypeOf(typeName);
		for (PrefabEditComponent& component : node.components) {
			if (component.data.Type() == type) return &component;
		}
		return nullptr;
	}


	/** Inspector の「Remove Component」と同じく一覧から外す。外したら true */
	bool RemoveEditComponent(PrefabEditNode& node, const char* typeName)
	{
		const TypeInfo type = ComponentRegistry::Get().TypeOf(typeName);
		for (size_t i = 0; i < node.components.size(); ++i) {
			if (node.components[i].data.Type() == type) {
				node.components.erase(node.components.begin() + static_cast<std::ptrdiff_t>(i));
				return true;
			}
		}
		return false;
	}


	/** Inspector の「+ Add Component」と同じく既定値の実体を足す */
	PrefabEditComponent& AddEditComponent(PrefabEditNode& node, const char* typeName)
	{
		node.components.push_back(PrefabEditComponent{ AlignedStorage(ComponentRegistry::Get().TypeOf(typeName)) });
		return node.components.back();
	}


	/** フィールドの編集の代わりに、疎な JSON を deserializePtr する */
	void PatchEditComponent(PrefabEditComponent& component, const char* jsonText)
	{
		const ComponentMeta* meta = ComponentRegistry::Get().Find(component.data.Type().GetHash());
		meta->deserializePtr(component.data.Get(), aq::util::JsonParser::ParseString(jsonText));
	}


	JsonValue SerializeEditComponent(const PrefabEditComponent& component)
	{
		const ComponentMeta* meta = ComponentRegistry::Get().Find(component.data.Type().GetHash());
		return Serialize(*meta, component.data);
	}


	/** オブジェクトの key の中の member を value にした写しを返す(key が無ければ作る) */
	JsonValue WithMember(const JsonValue& object, const char* key, const char* member, const JsonValue& value)
	{
		JsonValue inner = object[key].IsObject() ? object[key] : JsonValue::MakeObject();
		inner.Set(member, value);
		JsonValue out = object;
		out.Set(key, std::move(inner));
		return out;
	}


	/** オブジェクトの key の中から member を除いた写しを返す */
	JsonValue WithoutMember(const JsonValue& object, const char* key, const char* member)
	{
		JsonValue inner = JsonValue::MakeObject();
		for (const auto& [name, value] : object[key].GetObject()) {
			if (name != member) inner.Set(name, value);
		}
		JsonValue out = object;
		out.Set(key, std::move(inner));
		return out;
	}


	/** 書き出したノードをテキストにして読み直し、編集ノードへ読み込む(保存して読み直すのと同じ) */
	std::unique_ptr<PrefabEditNode> RereadNode(const JsonValue& written)
	{
		const std::string text = aq::util::JsonSerializer::Stringify(written);
		return aq::ecs::PrefabNodeFromJson(aq::util::JsonParser::ParseString(text));
	}


	/** 書き出した overrides を期待値と比べて報告する */
	void ReportOverrides(TestResults& results, const std::string& testName, const JsonValue& written, const JsonValue& expected)
	{
		const JsonValue& actual = OverridesOf(written);
		const bool passed = JsonEqualsExact(actual, expected);
		Report(results, testName, passed,
			passed ? std::string() : "期待 " + StringifyOneLine(expected) + " / 書き出し " + StringifyOneLine(actual));
	}


	/** T6 (a)〜(g): 参照ノードをプログラムで編集してから書き出す */
	void RunOverrideEditTests(TestResults& results)
	{
		const std::string levelPath = std::string(TEST_DATA_DIR) + "/" + OVERRIDE_TEST_LEVEL;
		const JsonValue   level     = aq::util::JsonParser::ParseFile(levelPath.c_str());
		const JsonValue*  source    = FindEntity(level, OVERRIDE_TEST_NODE);
		if (!source) {
			Report(results, "T6 編集試験", false, std::string("試験用のノードが無い: ") + levelPath + " " + OVERRIDE_TEST_NODE);
			return;
		}
		const JsonValue& raw = OverridesOf(*source);

		// (a) override のフィールドを変える → そのキーだけが増える(override に無かった scale を変える)
		{
			const std::string name = "T6 (a) override のフィールドを変える";
			std::unique_ptr<PrefabEditNode> node      = aq::ecs::PrefabNodeFromJson(*source);
			PrefabEditComponent*            transform = FindEditComponent(*node, "Transform");
			if (!transform) {
				Report(results, name, false, "Transform が読み込まれていない");
			} else {
				PatchEditComponent(*transform, "{\"scale\":[2,2,2]}");
				const JsonValue written       = aq::ecs::PrefabNodeToJson(*node);
				const JsonValue transformRaw  = raw["components"]["Transform"];
				JsonValue       transformWant = transformRaw;
				transformWant.Set("scale", aq::util::JsonParser::ParseString("[2,2,2]"));
				ReportOverrides(results, name, written, WithMember(raw, "components", "Transform", transformWant));
			}
		}

		// (b) 変えて元に戻す → 元と同じ
		{
			const std::string name = "T6 (b) 変えて元に戻す";
			std::unique_ptr<PrefabEditNode> node      = aq::ecs::PrefabNodeFromJson(*source);
			PrefabEditComponent*            transform = FindEditComponent(*node, "Transform");
			if (!transform) {
				Report(results, name, false, "Transform が読み込まれていない");
			} else {
				const JsonValue before = SerializeEditComponent(*transform);
				PatchEditComponent(*transform, "{\"position\":[7,7,7],\"scale\":[4,4,4]}");
				const ComponentMeta* meta = ComponentRegistry::Get().Find(transform->data.Type().GetHash());
				meta->deserializePtr(transform->data.Get(), before);
				ReportOverrides(results, name, aq::ecs::PrefabNodeToJson(*node), raw);
			}
		}

		// (c) override コンポーネントを外す → components から消える
		{
			const std::string name = "T6 (c) override コンポーネントを外す";
			std::unique_ptr<PrefabEditNode> node = aq::ecs::PrefabNodeFromJson(*source);
			if (!RemoveEditComponent(*node, "Spawner")) {
				Report(results, name, false, "Spawner が読み込まれていない");
			} else {
				ReportOverrides(results, name, aq::ecs::PrefabNodeToJson(*node), WithoutMember(raw, "components", "Spawner"));
			}
		}

		// (c) 外して同じ型を足し直す → 新しく足したコンポーネントとして全フィールドが components に入る
		{
			const std::string name = "T6 (c) 外して同じ型を足し直す";
			std::unique_ptr<PrefabEditNode> node = aq::ecs::PrefabNodeFromJson(*source);
			if (!RemoveEditComponent(*node, "Spawner")) {
				Report(results, name, false, "Spawner が読み込まれていない");
			} else {
				const JsonValue added = SerializeEditComponent(AddEditComponent(*node, "Spawner"));
				ReportOverrides(results, name, aq::ecs::PrefabNodeToJson(*node), WithMember(raw, "components", "Spawner", added));
			}
		}

		// (d) addedComponents のコンポーネントを変える → addedComponents 側が全フィールドで変わる
		{
			const std::string name = "T6 (d) addedComponents のコンポーネントを変える";
			std::unique_ptr<PrefabEditNode> node  = aq::ecs::PrefabNodeFromJson(*source);
			PrefabEditComponent*            audio = FindEditComponent(*node, "AudioSource");
			if (!audio) {
				Report(results, name, false, "addedComponents の AudioSource が読み込まれていない");
			} else {
				PatchEditComponent(*audio, "{\"volume\":0.25}");
				const JsonValue current = SerializeEditComponent(*audio);
				ReportOverrides(results, name, aq::ecs::PrefabNodeToJson(*node), WithMember(raw, "addedComponents", "AudioSource", current));
			}
		}

		// (e) Name を変える → 外側の name と overrides.name の両方が変わる
		{
			const std::string name    = "T6 (e) Name を変える";
			const std::string newName = "RenamedByTest";
			std::unique_ptr<PrefabEditNode> node = aq::ecs::PrefabNodeFromJson(*source);
			node->name = newName;
			const JsonValue written  = aq::ecs::PrefabNodeToJson(*node);
			JsonValue       expected = raw;
			expected.Set("name", JsonValue(newName));
			const bool outerOk = written["name"].IsString() && written["name"].AsString() == newName;
			if (!outerOk) {
				Report(results, name, false, "外側の name: \"" + written["name"].AsString() + "\"");
			} else {
				ReportOverrides(results, name, written, expected);
			}
		}

		// (f) addedComponents のコンポーネントを外す → 保存して読み直しても復活しない
		{
			const std::string name = "T6 (f) addedComponents のコンポーネントを外す";
			std::unique_ptr<PrefabEditNode> node = aq::ecs::PrefabNodeFromJson(*source);
			if (!RemoveEditComponent(*node, "AudioSource")) {
				Report(results, name, false, "addedComponents の AudioSource が読み込まれていない");
			} else {
				const JsonValue                 written = aq::ecs::PrefabNodeToJson(*node);
				std::unique_ptr<PrefabEditNode> reread  = RereadNode(written);
				const bool passed = FindEditComponent(*reread, "AudioSource") == nullptr
					&& !OverridesOf(written)["addedComponents"].Contains("AudioSource")
					&& !OverridesOf(written)["components"].Contains("AudioSource");
				Report(results, name, passed, passed ? std::string() : "書き出し " + StringifyOneLine(OverridesOf(written)));
			}
		}

		// (g) addedComponents のコンポーネントを外し、同じ型を足し直して値を変える → 読み直すと新しい値
		{
			const std::string name = "T6 (g) addedComponents を外して足し直す";
			std::unique_ptr<PrefabEditNode> node = aq::ecs::PrefabNodeFromJson(*source);
			if (!RemoveEditComponent(*node, "AudioSource")) {
				Report(results, name, false, "addedComponents の AudioSource が読み込まれていない");
			} else {
				PatchEditComponent(AddEditComponent(*node, "AudioSource"), "{\"volume\":0.75}");
				const JsonValue                 written = aq::ecs::PrefabNodeToJson(*node);
				std::unique_ptr<PrefabEditNode> reread  = RereadNode(written);
				const PrefabEditComponent*      audio   = FindEditComponent(*reread, "AudioSource");
				// addedComponents は後から丸ごと上書きする意味なので、古い値が残っていると新しい値が負ける
				const bool passed = audio != nullptr
					&& SerializeEditComponent(*audio)["volume"].AsFloat() == 0.75f
					&& !OverridesOf(written)["addedComponents"].Contains("AudioSource");
				Report(results, name, passed, passed ? std::string() : "書き出し " + StringifyOneLine(OverridesOf(written)));
			}
		}
	}


	/**
	 * T6 Level 全体の往復(E4b は LevelEditModel 経由。7.8 節「9.」)
	 *
	 * T6_Overrides.level.json(実体ノード・override 入りの参照ノード・2 段のインライン subLevel を含む)を
	 * LevelEditModel::FromJson → ToJson し、(1) 1 回目の結果と、それを読み直してもう一度書き出した
	 * 2 回目の結果が一致する(安定している)こと、(2) 入れ子の subLevel(Inner1 の中の Inner2)が
	 * 捨てられずに残ることを確かめる。ノード単位の中身は RunNodeRoundTripTests が既に確認済みなので、
	 * ここでは LevelEditModel 固有の関心(Level 全体の構造・入れ子の subLevel)だけを見る。
	 */
	void RunLevelModelRoundTripTest(TestResults& results)
	{
		const std::string path = std::string(TEST_DATA_DIR) + "/" + OVERRIDE_TEST_LEVEL;

		aq::level::LevelEditModel model;
		if (!model.LoadFile(path)) {
			Report(results, "T6 LevelEditModel 往復", false, "読み込み失敗: " + path);
			return;
		}
		const JsonValue first = model.ToJson();

		aq::level::LevelEditModel model2;
		if (!model2.FromJson(first)) {
			Report(results, "T6 LevelEditModel 往復", false, "2 回目の読み込みに失敗");
			return;
		}
		const JsonValue second = model2.ToJson();

		const bool stable = JsonEquals(first, second);
		Report(results, "T6 LevelEditModel 往復(安定)", stable,
			stable ? std::string() : "1 回目と 2 回目で違う: " + DiffKeys(first, second));

		// 入れ子の subLevel(Inner1 の中の Inner2)が残っているか。
		bool foundInner2 = false;
		if (first.Contains("subLevels") && first["subLevels"].IsArray()) {
			for (const JsonValue& sub : first["subLevels"].GetArray()) {
				if (!sub.Contains("level") || !sub["level"].IsObject()) continue;
				const JsonValue& inner1 = sub["level"];
				if (!inner1.Contains("subLevels") || !inner1["subLevels"].IsArray()) continue;
				for (const JsonValue& inner : inner1["subLevels"].GetArray()) {
					if (inner.Contains("level") && inner["level"].IsObject()
						&& inner["level"].Contains("name") && inner["level"]["name"].AsString() == "Inner2") {
						foundInner2 = true;
					}
				}
			}
		}
		Report(results, "T6 LevelEditModel 往復(入れ子の subLevel)", foundInner2,
			foundInner2 ? std::string() : "Inner2 が見つからない(入れ子の subLevel が捨てられている)");
	}


	/** T6 Level・Prefab の往復(E4a はノード単位、E4b は Level 全体を LevelEditModel 経由で) */
	void RunNodeRoundTripTests(TestResults& results, const Options& options)
	{
		RunNodeRoundTripDirectory(results, "TestData", TEST_DATA_DIR);
		if (options.assetsPath.empty()) {
			std::printf("        T6: --assets が無いので既存アセットは行わない\n");
		} else {
			RunNodeRoundTripDirectory(results, "Assets", options.assetsPath);
		}
		RunOverrideEditTests(results);
		RunLevelModelRoundTripTest(results);
	}


	/** source の各キーの値が、reread の同じキーと float として一致するか(reread の既定値の書き足しは見ない) */
	bool FieldsEqualAsFloat(const JsonValue& source, const JsonValue& reread, std::string& why)
	{
		for (const auto& [key, value] : source.GetObject()) {
			if (!JsonEquals(value, reread[key])) {
				why = key + ": 元 " + StringifyOneLine(value) + " / 読み直し " + StringifyOneLine(reread[key]);
				return false;
			}
		}
		return true;
	}


	/** T7 数値(ファイル): 編集ノードを通して書いたファイルを読み直し、float は float として、override は double として一致する */
	void RunNumberFileTests(TestResults& results)
	{
		namespace fs = std::filesystem;

		const std::string sourcePath = std::string(TEST_DATA_DIR) + "/" + NUMBER_TEST_LEVEL;
		const JsonValue   source     = aq::util::JsonParser::ParseFile(sourcePath.c_str());
		const JsonValue*  floatNode  = FindEntity(source, NUMBER_FLOAT_NODE);
		const JsonValue*  doubleNode = FindEntity(source, NUMBER_DOUBLE_NODE);
		if (!floatNode || !doubleNode) {
			Report(results, "T7 ファイル往復", false, "試験用のノードが無い: " + sourcePath);
			return;
		}

		// 編集ノードへ読み込んで書き出す(Level エディタの保存と同じく entities の各ノードを PrefabNodeToJson)
		JsonValue level    = JsonValue::MakeObject();
		JsonValue entities = JsonValue::MakeArray();
		for (const JsonValue& entity : source["entities"].GetArray()) {
			entities.PushBack(aq::ecs::PrefabNodeToJson(*aq::ecs::PrefabNodeFromJson(entity)));
		}
		level.Set("name", source["name"]);
		level.Set("entities", std::move(entities));

		// ファイルへ書いて読み直す
		std::error_code   ec;
		const fs::path    tempPath = fs::temp_directory_path(ec) / NUMBER_TEMP_FILE;
		const std::string tempText = tempPath.string();
		if (ec || !aq::util::JsonSerializer::WriteFile(tempText.c_str(), level)) {
			Report(results, "T7 ファイル往復", false, "一時ファイルに書けない: " + tempText);
			return;
		}
		const JsonValue reread = aq::util::JsonParser::ParseFile(tempText.c_str());
		fs::remove(tempPath, ec);

		// 通常のフィールド(float)
		{
			const JsonValue* rereadNode = FindEntity(reread, NUMBER_FLOAT_NODE);
			std::string      why;
			bool             passed     = rereadNode != nullptr;
			if (!passed) why = "読み直したファイルにノードが無い";
			for (const auto& [typeName, value] : (*floatNode)["components"].GetObject()) {
				if (!passed) break;
				passed = FieldsEqualAsFloat(value, (*rereadNode)["components"][typeName], why);
				if (!passed) why = typeName + "." + why;
			}
			Report(results, "T7 ファイル往復 float のフィールド", passed, why);
		}

		// override の値(double)
		{
			const JsonValue* rereadNode = FindEntity(reread, NUMBER_DOUBLE_NODE);
			const bool passed = rereadNode != nullptr && JsonEqualsExact(OverridesOf(*doubleNode), OverridesOf(*rereadNode));
			Report(results, "T7 ファイル往復 override の double", passed,
				passed ? std::string()
				       : "元 " + StringifyOneLine(OverridesOf(*doubleNode))
				         + " / 読み直し " + (rereadNode ? StringifyOneLine(OverridesOf(*rereadNode)) : std::string("(ノードなし)")));
		}
	}
#endif


#ifdef AQ_DEBUG_IMGUI
	/**
	 * T10 の試験用 Level
	 *
	 * 実体ノード A(子 A1(孫 A1a)、A2)・B、参照ノード Ref(相対パス)、インラインの subLevel(S1)、
	 * ファイル参照の subLevel(相対パス)を持つ。
	 */
	static constexpr const char* STRUCTURE_TEST_LEVEL_JSON = R"({
  "name": "T10",
  "entities": [
    { "name": "A", "components": { "Transform": {} }, "children": [
      { "name": "A1", "components": { "Transform": {} }, "children": [
        { "name": "A1a", "components": { "Transform": {} } } ] },
      { "name": "A2", "components": { "Transform": {} } } ] },
    { "name": "B", "components": { "Transform": {} } },
    { "name": "Ref", "prefab": "T6_Base.prefab.json" }
  ],
  "subLevels": [
    { "loadOnStart": true, "level": { "name": "Inline", "entities": [
      { "name": "S1", "components": { "Transform": {} } } ] } },
    { "loadOnStart": true, "level": "Other.level.json" }
  ]
})";

	/** 1 段目のインライン subLevel(Inline)と、ファイル参照の subLevel の添字 */
	static constexpr int STRUCTURE_INLINE_SUB = 0;
	static constexpr int STRUCTURE_FILE_SUB   = 1;

	/** 位置を指定しない(末尾) */
	static constexpr size_t STRUCTURE_APPEND  = aq::level::APPEND;


	/** ノードの並びを「A(A1(A1a),A2),B」の形の文字にする */
	std::string NodeOutline(const JsonValue& nodes)
	{
		std::string text;
		if (!nodes.IsArray()) return text;
		for (const JsonValue& node : nodes.GetArray()) {
			if (!text.empty()) text += ",";
			text += node["name"].AsString();
			if (node.Contains("children") && node["children"].IsArray() && node["children"].Size() > 0) {
				text += "(" + NodeOutline(node["children"]) + ")";
			}
		}
		return text;
	}


	/** Level 全体を「entities|[Inline:S1][file:パス]」の形の文字にする(1 段目の subLevel だけ) */
	std::string LevelOutline(const JsonValue& level)
	{
		std::string text = level.Contains("entities") ? NodeOutline(level["entities"]) : std::string();
		text += "|";
		if (level.Contains("subLevels") && level["subLevels"].IsArray()) {
			for (const JsonValue& sub : level["subLevels"].GetArray()) {
				const JsonValue& inner = sub["level"];
				if (inner.IsObject()) {
					text += "[" + inner["name"].AsString() + ":" + NodeOutline(inner["entities"]) + "]";
				} else {
					text += "[file:" + inner.AsString() + "]";
				}
			}
		}
		return text;
	}


	/** name のノードを nodes 以下から探す */
	const PrefabEditNode* FindNodeByName(const std::vector<std::unique_ptr<PrefabEditNode>>& nodes, const std::string& name)
	{
		for (const auto& node : nodes) {
			if (node->name == name) return node.get();
			if (const PrefabEditNode* found = FindNodeByName(node->children, name)) return found;
		}
		return nullptr;
	}


	/** モデルの中から name のノードの ID を探す(トップレベルと 1 段目のインライン subLevel)。無ければ 0 */
	uint32_t IdOf(const aq::level::LevelEditModel& model, const std::string& name)
	{
		if (const PrefabEditNode* node = FindNodeByName(model.GetEntities(), name)) return node->editId;
		for (const aq::level::SubLevelEdit& sub : model.GetSubLevels()) {
			if (!sub.isInline) continue;
			if (const PrefabEditNode* node = FindNodeByName(sub.entities, name)) return node->editId;
		}
		return 0;
	}


	/** Transform 付きの新しい実体ノード */
	std::unique_ptr<PrefabEditNode> MakeEntityNode(const char* name)
	{
		auto node  = std::make_unique<PrefabEditNode>();
		node->name = name;
		aq::ecs::PrefabNodeEnsureTransform(*node);
		return node;
	}


	/** T10 の試験用 Level を読み込む。読めなければ false */
	bool LoadStructureTestModel(aq::level::LevelEditModel& model)
	{
		return model.FromJson(aq::util::JsonParser::ParseString(STRUCTURE_TEST_LEVEL_JSON));
	}


	/** 並びが期待どおりかを 1 件として出す(違えば、期待と実際を説明に出す) */
	void ReportOutline(TestResults& results, const std::string& name, const aq::level::LevelEditModel& model, const std::string& expected)
	{
		const std::string actual = LevelOutline(model.ToJson());
		Report(results, name, actual == expected, actual == expected ? std::string() : "期待 " + expected + " / 実際 " + actual);
	}


	/** T10 (a): InsertNode(トップ・子・subLevel のルート)で ID が振られ、ToJson の位置に出る。失敗する挿入はモデルを変えない */
	void RunStructureInsertTest(TestResults& results)
	{
		const std::string name = "T10 (a) InsertNode";
		aq::level::LevelEditModel model;
		if (!LoadStructureTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }

		// トップレベルの 1 番目(B の前)。子を持つノードは、子孫にも ID が振られる
		auto top = MakeEntityNode("N1");
		top->children.push_back(MakeEntityNode("N1c"));
		const uint32_t topId      = model.InsertNode(aq::level::NodeParent{ 0, -1 }, 1, std::move(top));
		const uint32_t topChildId = IdOf(model, "N1c");
		ReportOutline(results, name + " トップ", model, "A(A1(A1a),A2),N1(N1c),B,Ref|[Inline:S1][file:Other.level.json]");

		// 子(A1 の末尾)
		const uint32_t childId = model.InsertNode(aq::level::NodeParent{ IdOf(model, "A1"), -1 }, STRUCTURE_APPEND, MakeEntityNode("N2"));
		ReportOutline(results, name + " 子", model, "A(A1(A1a,N2),A2),N1(N1c),B,Ref|[Inline:S1][file:Other.level.json]");

		// subLevel のルート(先頭)
		const uint32_t subId = model.InsertNode(aq::level::NodeParent{ 0, STRUCTURE_INLINE_SUB }, 0, MakeEntityNode("N3"));
		ReportOutline(results, name + " subLevel", model, "A(A1(A1a,N2),A2),N1(N1c),B,Ref|[Inline:N3,S1][file:Other.level.json]");

		// 範囲外の index は末尾
		const uint32_t endId = model.InsertNode(aq::level::NodeParent{ 0, -1 }, 99, MakeEntityNode("N4"));
		ReportOutline(results, name + " 範囲外は末尾", model, "A(A1(A1a,N2),A2),N1(N1c),B,Ref,N4|[Inline:N3,S1][file:Other.level.json]");

		// ID は 0 でなく、すべて違い、FindNode で引ける
		const uint32_t ids[] = { topId, topChildId, childId, subId, endId };
		bool idsOk = true;
		for (size_t i = 0; i < std::size(ids); ++i) {
			if (ids[i] == 0 || model.FindNode(ids[i]) == nullptr) idsOk = false;
			for (size_t j = i + 1; j < std::size(ids); ++j) {
				if (ids[i] == ids[j]) idsOk = false;
			}
		}
		Report(results, name + " ID", idsOk, idsOk ? std::string() : "ID が 0・重複・引けない");

		// 採番済みの ID は変えない(取り外した A を同じ ID のまま戻す)
		const uint32_t idA = IdOf(model, "A");
		auto detached = model.DetachNode(idA);
		const uint32_t reinserted = detached ? model.InsertNode(aq::level::NodeParent{ 0, -1 }, 0, std::move(detached)) : 0;
		Report(results, name + " 採番済みは変えない", reinserted == idA && IdOf(model, "A") == idA,
			"元 " + std::to_string(idA) + " / 戻した後 " + std::to_string(reinserted));

		// 失敗する挿入は 0 を返し、モデルを変えない
		const JsonValue before = model.ToJson();
		const uint32_t failRef  = model.InsertNode(aq::level::NodeParent{ IdOf(model, "Ref"), -1 }, 0, MakeEntityNode("X"));
		const uint32_t failFile = model.InsertNode(aq::level::NodeParent{ 0, STRUCTURE_FILE_SUB }, 0, MakeEntityNode("X"));
		const uint32_t failSub  = model.InsertNode(aq::level::NodeParent{ 0, 9 }, 0, MakeEntityNode("X"));
		const uint32_t failNone = model.InsertNode(aq::level::NodeParent{ 99999, -1 }, 0, MakeEntityNode("X"));
		const uint32_t failNull = model.InsertNode(aq::level::NodeParent{ 0, -1 }, 0, nullptr);
		const bool failed = failRef == 0 && failFile == 0 && failSub == 0 && failNone == 0 && failNull == 0
			&& JsonEquals(before, model.ToJson());
		Report(results, name + " 失敗はモデルを変えない", failed, failed ? std::string() : "失敗するはずの挿入が通ったか、モデルが変わった");
	}


	/** T10 (b): DetachNode で外したサブツリーは子孫の editId を保ち、元の位置へ戻すと ToJson が元と一致する */
	void RunStructureDetachTest(TestResults& results)
	{
		const std::string name = "T10 (b) DetachNode";
		aq::level::LevelEditModel model;
		if (!LoadStructureTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }

		const JsonValue original = model.ToJson();
		const uint32_t  idA   = IdOf(model, "A");
		const uint32_t  idA1  = IdOf(model, "A1");
		const uint32_t  idA1a = IdOf(model, "A1a");
		const uint32_t  idA2  = IdOf(model, "A2");

		aq::level::NodeParent parent{ 12345, 12345 };
		size_t                index = 12345;
		auto detached = model.DetachNode(idA, &parent, &index);
		if (!detached) { Report(results, name, false, "取り外せない"); return; }

		const bool idsKept = detached->editId == idA && detached->children.size() == 2
			&& detached->children[0]->editId == idA1 && detached->children[1]->editId == idA2
			&& detached->children[0]->children.size() == 1 && detached->children[0]->children[0]->editId == idA1a;
		Report(results, name + " editId を保つ", idsKept, idsKept ? std::string() : "取り外したサブツリーの editId が変わった");

		const std::string afterDetach = LevelOutline(model.ToJson());
		const bool        removed     = afterDetach == "B,Ref|[Inline:S1][file:Other.level.json]"
			&& model.FindNode(idA) == nullptr && model.FindNode(idA1a) == nullptr;
		Report(results, name + " 外した後", removed, "外した後の並び: " + afterDetach);

		const bool placeOk = parent.nodeId == 0 && parent.subLevelIndex == -1 && index == 0;
		Report(results, name + " 元の置き場所", placeOk,
			"nodeId " + std::to_string(parent.nodeId) + " / subLevelIndex " + std::to_string(parent.subLevelIndex) + " / index " + std::to_string(index));

		const uint32_t back     = model.InsertNode(parent, index, std::move(detached));
		const bool     restored = back == idA && JsonEquals(original, model.ToJson());
		Report(results, name + " 元の位置へ戻す", restored, restored ? std::string() : "戻した後の ToJson が元と違う");

		const bool found = model.FindNode(idA) != nullptr && model.FindNode(idA)->name == "A"
			&& model.FindNode(idA1a) != nullptr && model.FindNode(idA1a)->name == "A1a";
		Report(results, name + " FindNode", found, found ? std::string() : "戻した後に同じ ID で引けない");

		// const 版の FindNode と FindParent
		const aq::level::LevelEditModel& constModel = model;
		aq::level::NodeParent            childParent;
		size_t                           childIndex = 0;
		const bool hasParent = constModel.FindParent(idA1a, childParent, childIndex);
		Report(results, name + " FindParent", hasParent && childParent.nodeId == idA1 && childIndex == 0 && constModel.FindNode(idA1) != nullptr,
			"nodeId " + std::to_string(childParent.nodeId) + " / index " + std::to_string(childIndex));

		// 無い ID は nullptr でモデルを変えない
		const bool missing = model.DetachNode(99999) == nullptr && JsonEquals(original, model.ToJson());
		Report(results, name + " 無い ID", missing, "無い ID の取り外しがモデルを変えた");
	}


	/** T10 (c): MoveNode でトップ ↔ 子 ↔ subLevel のルートへ、子孫ごと移る */
	void RunStructureMoveTest(TestResults& results)
	{
		const std::string name = "T10 (c) MoveNode";
		aq::level::LevelEditModel model;
		if (!LoadStructureTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }

		const uint32_t idA   = IdOf(model, "A");
		const uint32_t idA1  = IdOf(model, "A1");
		const uint32_t idA1a = IdOf(model, "A1a");
		const uint32_t idA2  = IdOf(model, "A2");
		const uint32_t idB   = IdOf(model, "B");

		// トップ → 子
		bool allMoved = model.MoveNode(idB, aq::level::NodeParent{ idA, -1 }, STRUCTURE_APPEND);
		ReportOutline(results, name + " トップ → 子", model, "A(A1(A1a),A2,B),Ref|[Inline:S1][file:Other.level.json]");

		// 子 → トップ(先頭)
		allMoved = model.MoveNode(idA2, aq::level::NodeParent{ 0, -1 }, 0) && allMoved;
		ReportOutline(results, name + " 子 → トップ", model, "A2,A(A1(A1a),B),Ref|[Inline:S1][file:Other.level.json]");

		// 子(孫つき)→ subLevel のルート。孫の ID が変わらず、親が A1 のまま
		allMoved = model.MoveNode(idA1, aq::level::NodeParent{ 0, STRUCTURE_INLINE_SUB }, STRUCTURE_APPEND) && allMoved;
		ReportOutline(results, name + " 子 → subLevel", model, "A2,A(B),Ref|[Inline:S1,A1(A1a)][file:Other.level.json]");
		aq::level::NodeParent parent;
		size_t                index = 0;
		const bool subOk = model.FindParent(idA1, parent, index) && parent.nodeId == 0 && parent.subLevelIndex == STRUCTURE_INLINE_SUB && index == 1
			&& model.FindParent(idA1a, parent, index) && parent.nodeId == idA1 && index == 0
			&& model.FindNode(idA1a) != nullptr && model.FindNode(idA1a)->name == "A1a";
		Report(results, name + " subLevel の中の親子", subOk, subOk ? std::string() : "subLevel へ移した後の親・ID が違う");

		// subLevel のルート → 別のノードの子(subLevel をまたぐ)
		allMoved = model.MoveNode(idA1, aq::level::NodeParent{ idA, -1 }, 0) && allMoved;
		ReportOutline(results, name + " subLevel → 子", model, "A2,A(A1(A1a),B),Ref|[Inline:S1][file:Other.level.json]");

		// 同じ列の中で後ろへ動かすときの index は、取り外した後の添字([A2, A, Ref] から A2 を index 1 へ → A, A2, Ref)
		allMoved = model.MoveNode(idA2, aq::level::NodeParent{ 0, -1 }, 1) && allMoved;
		ReportOutline(results, name + " 同じ列の中で後ろへ", model, "A(A1(A1a),B),A2,Ref|[Inline:S1][file:Other.level.json]");

		// 同じ親の子の中で、末尾へ
		allMoved = model.MoveNode(idA1, aq::level::NodeParent{ idA, -1 }, STRUCTURE_APPEND) && allMoved;
		ReportOutline(results, name + " 同じ親の末尾へ", model, "A(B,A1(A1a)),A2,Ref|[Inline:S1][file:Other.level.json]");

		// 参照ノード自身は、行き先が有効なら移せる
		allMoved = model.MoveNode(IdOf(model, "Ref"), aq::level::NodeParent{ idA2, -1 }, 0) && allMoved;
		ReportOutline(results, name + " 参照ノードを動かす", model, "A(B,A1(A1a)),A2(Ref)|[Inline:S1][file:Other.level.json]");

		Report(results, name + " 戻り値", allMoved, "有効な移動が false を返した");
	}


	/** T10 (d): 自分・子孫・参照ノード・ファイル参照の subLevel への移動と、参照ノードへの挿入は false でモデルが変わらない */
	void RunStructureRejectTest(TestResults& results)
	{
		const std::string name = "T10 (d) 受け付けない操作";
		aq::level::LevelEditModel model;
		if (!LoadStructureTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }

		const JsonValue original = model.ToJson();
		const uint32_t  idA   = IdOf(model, "A");
		const uint32_t  idA1a = IdOf(model, "A1a");
		const uint32_t  idB   = IdOf(model, "B");
		const uint32_t  idRef = IdOf(model, "Ref");

		struct Case
		{
			const char* label;
			bool        result;
		};
		const Case cases[] = {
			{ "自分の下へ",                 model.MoveNode(idA, aq::level::NodeParent{ idA, -1 }, 0) },
			{ "子孫の下へ",                 model.MoveNode(idA, aq::level::NodeParent{ idA1a, -1 }, 0) },
			{ "参照ノードの下へ",           model.MoveNode(idB, aq::level::NodeParent{ idRef, -1 }, 0) },
			{ "ファイル参照の subLevel へ", model.MoveNode(idB, aq::level::NodeParent{ 0, STRUCTURE_FILE_SUB }, 0) },
			{ "範囲外の subLevel へ",       model.MoveNode(idB, aq::level::NodeParent{ 0, 9 }, 0) },
			{ "無いノードの下へ",           model.MoveNode(idB, aq::level::NodeParent{ 99999, -1 }, 0) },
			{ "無いノードを移す",           model.MoveNode(99999, aq::level::NodeParent{ 0, -1 }, 0) },
		};
		bool        allRejected = true;
		std::string accepted;
		for (const Case& c : cases) {
			if (c.result) {
				allRejected = false;
				accepted += std::string(accepted.empty() ? "" : ", ") + c.label;
			}
		}
		Report(results, name + " 移動は false", allRejected, allRejected ? std::string() : "通ってしまった: " + accepted);

		const uint32_t insertedUnderRef = model.InsertNode(aq::level::NodeParent{ idRef, -1 }, 0, MakeEntityNode("X"));
		Report(results, name + " 参照ノードへの挿入は 0", insertedUnderRef == 0, "ID " + std::to_string(insertedUnderRef) + " を返した");

		const bool unchanged = JsonEquals(original, model.ToJson());
		Report(results, name + " モデルは変わらない", unchanged, unchanged ? std::string() : "ToJson が元と違う: " + LevelOutline(model.ToJson()));
	}


	/** T10 (e): SetNodeName */
	void RunStructureRenameTest(TestResults& results)
	{
		const std::string name = "T10 (e) SetNodeName";
		aq::level::LevelEditModel model;
		if (!LoadStructureTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }

		const bool renamed = model.SetNodeName(IdOf(model, "A1a"), "Renamed")
			&& model.SetNodeName(IdOf(model, "Ref"), "RefRenamed")
			&& model.SetNodeName(IdOf(model, "S1"), "S1Renamed");
		Report(results, name + " 戻り値", renamed, "false を返した");
		ReportOutline(results, name, model, "A(A1(Renamed),A2),B,RefRenamed|[Inline:S1Renamed][file:Other.level.json]");

		const JsonValue before  = model.ToJson();
		const bool      missing = model.SetNodeName(99999, "X");
		Report(results, name + " 無い ID", !missing && JsonEquals(before, model.ToJson()), "無い ID の変更が通った / モデルが変わった");
	}


	/** T10 (e'): HasRelativeReferences は、相対の prefab / subLevel の path があるときだけ true */
	void RunStructureRelativeReferenceTest(TestResults& results)
	{
		struct Case
		{
			const char* label;
			const char* json;
			bool        expected;
		};
		const Case cases[] = {
			{ "参照なし", R"({"entities":[{"name":"A","components":{"Transform":{}}}],"subLevels":[{"level":{"name":"I","entities":[{"name":"S"}]}}]})", false },
			{ "絶対パスだけ", R"({"entities":[{"name":"R","prefab":"/abs/x.prefab.json"},{"name":"D","prefab":"C:/abs/y.prefab.json"},{"name":"W","prefab":"C:\\abs\\z.prefab.json"}],"subLevels":[{"level":"D:/abs/a.level.json"},{"level":"/abs/b.level.json"}]})", false },
			{ "トップの相対 prefab", R"({"entities":[{"name":"R","prefab":"Assets/x.prefab.json"}]})", true },
			{ "子孫の相対 prefab", R"({"entities":[{"name":"A","children":[{"name":"B","children":[{"name":"R","prefab":"x.prefab.json"}]}]}]})", true },
			{ "インライン subLevel の相対 prefab", R"({"entities":[],"subLevels":[{"level":{"name":"I","entities":[{"name":"R","prefab":"x.prefab.json"}]}}]})", true },
			{ "入れ子のインライン subLevel の相対 prefab", R"({"entities":[],"subLevels":[{"level":{"name":"I","entities":[],"subLevels":[{"level":{"name":"J","entities":[{"name":"R","prefab":"x.prefab.json"}]}}]}}]})", true },
			{ "ファイル参照の相対 path", R"({"entities":[],"subLevels":[{"level":"Other.level.json"}]})", true },
			{ "入れ子のファイル参照の相対 path", R"({"entities":[],"subLevels":[{"level":{"name":"I","entities":[],"subLevels":[{"level":"Other.level.json"}]}}]})", true },
			{ "絶対と相対が混ざる", R"({"entities":[{"name":"R","prefab":"/abs/x.prefab.json"}],"subLevels":[{"level":"Other.level.json"}]})", true },
		};
		for (const Case& c : cases) {
			const std::string         name = std::string("T10 (e') HasRelativeReferences ") + c.label;
			aq::level::LevelEditModel model;
			if (!model.FromJson(aq::util::JsonParser::ParseString(c.json))) {
				Report(results, name, false, "試験用 Level を読み込めない");
				continue;
			}
			const bool actual = model.HasRelativeReferences();
			Report(results, name, actual == c.expected, std::string("期待 ") + (c.expected ? "true" : "false"));
		}

		// 操作の結果が反映される(相対の参照ノードを外すと false、戻すと true)
		aq::level::LevelEditModel model;
		const std::string         name = "T10 (e') 操作の結果が反映される";
		if (!model.FromJson(aq::util::JsonParser::ParseString(R"({"entities":[{"name":"R","prefab":"x.prefab.json"}]})"))) {
			Report(results, name, false, "試験用 Level を読み込めない");
			return;
		}
		auto       detached    = model.DetachNode(IdOf(model, "R"));
		const bool afterDetach = model.HasRelativeReferences();
		model.InsertNode(aq::level::NodeParent{ 0, -1 }, 0, std::move(detached));
		const bool afterInsert = model.HasRelativeReferences();
		Report(results, name, !afterDetach && afterInsert,
			std::string("外した後 ") + (afterDetach ? "true" : "false") + " / 戻した後 " + (afterInsert ? "true" : "false"));
	}


	/** T10 (f): 操作の後に ToJson → FromJson → ToJson が一致する(保存できる形のまま) */
	void RunStructureRoundTripTest(TestResults& results)
	{
		const std::string name = "T10 (f) 操作後の往復";
		aq::level::LevelEditModel model;
		if (!LoadStructureTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }

		model.InsertNode(aq::level::NodeParent{ IdOf(model, "A1"), -1 }, STRUCTURE_APPEND, MakeEntityNode("N"));
		model.MoveNode(IdOf(model, "A1"), aq::level::NodeParent{ 0, STRUCTURE_INLINE_SUB }, 0);
		model.MoveNode(IdOf(model, "B"), aq::level::NodeParent{ IdOf(model, "A"), -1 }, 0);
		model.SetNodeName(IdOf(model, "A2"), "A2Renamed");
		auto detached = model.DetachNode(IdOf(model, "S1"));
		model.InsertNode(aq::level::NodeParent{ 0, -1 }, STRUCTURE_APPEND, std::move(detached));

		const JsonValue           first = model.ToJson();
		aq::level::LevelEditModel model2;
		if (!model2.FromJson(first)) { Report(results, name, false, "読み直せない"); return; }
		const JsonValue second = model2.ToJson();
		const bool      stable = JsonEquals(first, second);
		Report(results, name, stable, stable ? std::string() : "1 回目と 2 回目で違う: " + DiffKeys(first, second));
	}


	/**
	 * T10 構造操作
	 *
	 * LevelEditModel のノードの挿入・取り外し・移動・名前の変更と、相対参照の判定を、画面も Engine も作らずに試す
	 * (モデルの JSON と ComponentRegistry だけを使う)。
	 */
	void RunStructureEditTests(TestResults& results)
	{
		RunStructureInsertTest(results);
		RunStructureDetachTest(results);
		RunStructureMoveTest(results);
		RunStructureRejectTest(results);
		RunStructureRenameTest(results);
		RunStructureRelativeReferenceTest(results);
		RunStructureRoundTripTest(results);
	}


	/** T11 で参照ノードを持つ試験用 Level(T6_Overrides.level.json)の、参照ノードの名前(RefFull は overrides.name が実行時の名前) */
	static constexpr const char* VALUE_REF_FULL_NAME  = "RefFullRenamed";
	static constexpr const char* VALUE_REF_PLAIN_NAME = "RefPlain";


	/** T11 の試験用 Level(TestData の T6_Overrides.level.json)を読み込む。基準ディレクトリは TestData になる */
	bool LoadValueTestModel(aq::level::LevelEditModel& model)
	{
		const std::string path = std::string(TEST_DATA_DIR) + "/" + OVERRIDE_TEST_LEVEL;
		return model.LoadFile(path);
	}


	/** name のノードを書き出した JSON(無ければ Null) */
	JsonValue NodeJsonOf(const aq::level::LevelEditModel& model, const std::string& name)
	{
		const PrefabEditNode* node = model.FindNode(IdOf(model, name));
		return node ? aq::ecs::PrefabNodeToJson(*node) : JsonValue();
	}


	/** 参照ノード 1 つだけの Level の JSON(参照ノードの名前は R) */
	JsonValue MakeReferenceLevelJson(const std::string& prefabPath)
	{
		JsonValue entity = JsonValue::MakeObject();
		entity.Set("name", JsonValue(std::string("R")));
		entity.Set("prefab", JsonValue(prefabPath));
		JsonValue entities = JsonValue::MakeArray();
		entities.PushBack(std::move(entity));
		JsonValue level = JsonValue::MakeObject();
		level.Set("name", JsonValue(std::string("T11_Ref")));
		level.Set("entities", std::move(entities));
		return level;
	}


	/** 2 つのノードの JSON が一字一句同じかを 1 件として出す */
	void ReportNodeEquals(TestResults& results, const std::string& name, const JsonValue& actual, const JsonValue& expected)
	{
		const bool passed = JsonEqualsExact(actual, expected);
		Report(results, name, passed, passed ? std::string() : "期待 " + StringifyOneLine(expected) + " / 実際 " + StringifyOneLine(actual));
	}


	/** T11 (a): 実体ノードの SetComponentField(float・Vector3・パス)で、そのキーだけが変わる */
	void RunValueEntityTest(TestResults& results)
	{
		const std::string name = "T11 (a) 実体ノードの SetComponentField";
		aq::level::LevelEditModel model;
		if (!LoadValueTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }

		const uint32_t  idChild      = IdOf(model, "InlineChild");
		const uint32_t  idInline     = IdOf(model, "Inline");
		const JsonValue beforeChild  = NodeJsonOf(model, "InlineChild");

		// float(Spawner.interval)
		const bool floatSet = model.SetComponentField(idChild, "Spawner", "interval", JsonValue(3.0));
		JsonValue  spawner  = beforeChild["components"]["Spawner"];
		spawner.Set("interval", JsonValue(3.0));
		JsonValue expectedChild = WithMember(beforeChild, "components", "Spawner", spawner);
		ReportNodeEquals(results, name + " float", NodeJsonOf(model, "InlineChild"), expectedChild);

		// パス(Spawner.prefab。文字列を入れるだけでリソースは読まない)
		const bool pathSet = model.SetComponentField(idChild, "Spawner", "prefab", JsonValue(std::string("x.prefab.json")));
		spawner.Set("prefab", JsonValue(std::string("x.prefab.json")));
		expectedChild = WithMember(beforeChild, "components", "Spawner", spawner);
		ReportNodeEquals(results, name + " パス", NodeJsonOf(model, "InlineChild"), expectedChild);

		// Vector3(Transform.position)
		// Inline は子(InlineChild)を含むので、期待値は子を変えた後の JSON から作る
		const JsonValue inlineBeforeVector = NodeJsonOf(model, "Inline");
		const JsonValue position     = aq::util::JsonParser::ParseString("[4,5,6]");
		const bool      vectorSet    = model.SetComponentField(idInline, "Transform", "position", position);
		JsonValue       transform    = inlineBeforeVector["components"]["Transform"];
		transform.Set("position", position);
		ReportNodeEquals(results, name + " Vector3", NodeJsonOf(model, "Inline"), WithMember(inlineBeforeVector, "components", "Transform", transform));

		// ほかのノードは変わらない
		ReportNodeEquals(results, name + " ほかのノードは変わらない", NodeJsonOf(model, "InlineChild"), expectedChild);
		Report(results, name + " 戻り値", floatSet && pathSet && vectorSet, "false を返した");
	}


	/** T11 (b): 参照ノードで override の無いコンポーネントのキーを変えると、そのキーだけが overrides.components.<型> に増える */
	void RunValueReferenceNewOverrideTest(TestResults& results)
	{
		const std::string name = "T11 (b) override の無いコンポーネント";
		aq::level::LevelEditModel model;
		if (!LoadValueTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }

		const uint32_t id = IdOf(model, VALUE_REF_PLAIN_NAME);
		const bool     ok = model.SetComponentField(id, "Spawner", "interval", JsonValue(2.0));
		const JsonValue expected = aq::util::JsonParser::ParseString(R"({"components":{"Spawner":{"interval":2}}})");
		ReportOverrides(results, name, NodeJsonOf(model, VALUE_REF_PLAIN_NAME), expected);
		Report(results, name + " 戻り値", ok, "false を返した");

		// 参照先の名前とパスは変わらない
		const JsonValue written = NodeJsonOf(model, VALUE_REF_PLAIN_NAME);
		Report(results, name + " prefab", written["prefab"].IsString() && written["prefab"].AsString() == "T6_Base.prefab.json",
			"prefab: " + written["prefab"].AsString());
	}


	/** T11 (c): override のある(出どころ components)コンポーネントでは、そのキーだけが足される */
	void RunValueReferenceExistingOverrideTest(TestResults& results)
	{
		const std::string name = "T11 (c) override のあるコンポーネント";
		aq::level::LevelEditModel model;
		if (!LoadValueTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }

		const std::string levelPath = std::string(TEST_DATA_DIR) + "/" + OVERRIDE_TEST_LEVEL;
		const JsonValue   level     = aq::util::JsonParser::ParseFile(levelPath.c_str());
		const JsonValue*  source    = FindEntity(level, OVERRIDE_TEST_NODE);
		if (!source) { Report(results, name, false, "試験用のノードが無い"); return; }
		const JsonValue& raw = OverridesOf(*source);

		// Transform.scale(override に無いキー)を変える。position の override は一字一句変わらない
		const uint32_t id = IdOf(model, VALUE_REF_FULL_NAME);
		const bool     ok = model.SetComponentField(id, "Transform", "scale", aq::util::JsonParser::ParseString("[2,2,2]"));
		JsonValue      transformWant = raw["components"]["Transform"];
		transformWant.Set("scale", aq::util::JsonParser::ParseString("[2,2,2]"));
		ReportOverrides(results, name, NodeJsonOf(model, VALUE_REF_FULL_NAME), WithMember(raw, "components", "Transform", transformWant));
		Report(results, name + " 戻り値", ok, "false を返した");
	}


	/** T11 (c'): 付け替え。Prefab の値(3)を既定値(-1)に変えるとそのキーが書かれ、3 → 5 → 3 は何も増えない */
	void RunValueRebaseTest(TestResults& results)
	{
		const std::string name = "T11 (c') 基準の付け替え";

		// Prefab で 3(既定値は -1)・override 無し。-1 にすると、-1 で書かれる
		{
			aq::level::LevelEditModel model;
			if (!LoadValueTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			const uint32_t id = IdOf(model, VALUE_REF_PLAIN_NAME);
			const bool     ok = model.SetComponentField(id, "Spawner", "maxCount", JsonValue(-1.0));
			ReportOverrides(results, name + " 3 → -1", NodeJsonOf(model, VALUE_REF_PLAIN_NAME),
				aq::util::JsonParser::ParseString(R"({"components":{"Spawner":{"maxCount":-1}}})"));
			Report(results, name + " 3 → -1 の戻り値", ok, "false を返した");
		}

		// 3 → 5 → 3 は、overrides を作らない(空の components も作らない)
		{
			aq::level::LevelEditModel model;
			if (!LoadValueTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			const uint32_t id = IdOf(model, VALUE_REF_PLAIN_NAME);
			const bool     ok = model.SetComponentField(id, "Spawner", "maxCount", JsonValue(5.0))
				&& model.SetComponentField(id, "Spawner", "maxCount", JsonValue(3.0));
			ReportOverrides(results, name + " 3 → 5 → 3", NodeJsonOf(model, VALUE_REF_PLAIN_NAME), JsonValue::MakeObject());
			Report(results, name + " 3 → 5 → 3 の戻り値", ok, "false を返した");
		}

		// override の疎な JSON にあるキー(interval)を持つコンポーネントで、別のキー(maxCount)を変えても、既存のキーは一字一句変わらない
		{
			aq::level::LevelEditModel model;
			if (!LoadValueTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }

			const std::string levelPath = std::string(TEST_DATA_DIR) + "/" + OVERRIDE_TEST_LEVEL;
			const JsonValue   level     = aq::util::JsonParser::ParseFile(levelPath.c_str());
			const JsonValue*  source    = FindEntity(level, OVERRIDE_TEST_NODE);
			if (!source) { Report(results, name, false, "試験用のノードが無い"); return; }
			const JsonValue& raw = OverridesOf(*source);

			const uint32_t id = IdOf(model, VALUE_REF_FULL_NAME);
			const bool     ok = model.SetComponentField(id, "Spawner", "maxCount", JsonValue(7.0));
			JsonValue      spawnerWant = raw["components"]["Spawner"];
			spawnerWant.Set("maxCount", JsonValue(7.0));
			ReportOverrides(results, name + " 既存のキーを保つ", NodeJsonOf(model, VALUE_REF_FULL_NAME),
				WithMember(raw, "components", "Spawner", spawnerWant));
			Report(results, name + " 既存のキーを保つ 戻り値", ok, "false を返した");
		}
	}


	/** T11 (d): 変えて元に戻すと元と一致する(実体ノードも参照ノードも) */
	void RunValueRevertTest(TestResults& results)
	{
		const std::string name = "T11 (d) 変えて元に戻す";
		aq::level::LevelEditModel model;
		if (!LoadValueTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }

		// 参照ノードの元の値は、Prefab 側の値を含む解決済みの値から取る
		const uint32_t idFull  = IdOf(model, VALUE_REF_FULL_NAME);
		const uint32_t idPlain = IdOf(model, VALUE_REF_PLAIN_NAME);
		JsonValue      resolvedFull;
		JsonValue      resolvedPlain;
		if (!model.ResolveReferenceComponents(idFull, resolvedFull) || !model.ResolveReferenceComponents(idPlain, resolvedPlain)) {
			Report(results, name, false, "参照ノードを解決できない");
			return;
		}
		// 解決済みの値は Prefab ファイルに書かれた疎な JSON なので、キーが無ければ既定値が元の値になる
		const JsonValue originalScale    = resolvedFull["Transform"].Contains("scale")
			? resolvedFull["Transform"]["scale"] : aq::util::JsonParser::ParseString("[1,1,1]");
		const JsonValue originalPosition = resolvedPlain["Transform"].Contains("position")
			? resolvedPlain["Transform"]["position"] : aq::util::JsonParser::ParseString("[0,0,0]");

		const JsonValue original = model.ToJson();
		const bool ok =
			model.SetComponentField(IdOf(model, "InlineChild"), "Spawner", "interval", JsonValue(9.0))
			&& model.SetComponentField(IdOf(model, "InlineChild"), "Spawner", "interval", JsonValue(0.5))
			&& model.SetComponentField(idFull, "Transform", "scale", aq::util::JsonParser::ParseString("[2,2,2]"))
			&& model.SetComponentField(idFull, "Transform", "scale", originalScale)
			&& model.SetComponentField(idPlain, "Transform", "position", aq::util::JsonParser::ParseString("[9,9,9]"))
			&& model.SetComponentField(idPlain, "Transform", "position", originalPosition);
		Report(results, name + " 戻り値", ok, "false を返した");

		const JsonValue after = model.ToJson();
		const bool      same  = JsonEqualsExact(original, after);
		Report(results, name, same, same ? std::string() : "元と違う: " + StringifyOneLine(after));
	}


	/** T11 (e): ResolveReferenceComponents が Prefab 側の値と override を反映する。直接の参照先が無いと false */
	void RunValueResolveTest(TestResults& results)
	{
		namespace fs = std::filesystem;

		const std::string name = "T11 (e) ResolveReferenceComponents";
		{
			aq::level::LevelEditModel model;
			if (!LoadValueTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }

			// RefFull: override の値(Spawner.interval 2.5、Transform.position)と Prefab 側の値(Spawner.maxCount 3)、追加(AudioSource)、除去(AudioListener)
			JsonValue   full;
			std::string error;
			const bool  fullOk = model.ResolveReferenceComponents(IdOf(model, VALUE_REF_FULL_NAME), full, &error);
			const bool  fullValues = fullOk && full.IsObject()
				&& full["Spawner"]["interval"].AsDouble() == 2.5 && full["Spawner"]["maxCount"].AsDouble() == 3.0
				&& full["Transform"]["position"][0].AsDouble() == 1.5
				&& full.Contains("AudioSource") && !full.Contains("AudioListener");
			Report(results, name + " override あり", fullValues, fullOk ? "解決した値: " + StringifyOneLine(full) : error);

			// RefPlain: Prefab 側の値そのまま
			JsonValue  plain;
			const bool plainOk = model.ResolveReferenceComponents(IdOf(model, VALUE_REF_PLAIN_NAME), plain, &error);
			const bool plainValues = plainOk && plain.IsObject()
				&& plain["Spawner"]["interval"].AsDouble() == 1.0 && plain["Spawner"]["maxCount"].AsDouble() == 3.0
				&& plain.Contains("AudioListener");
			Report(results, name + " override なし", plainValues, plainOk ? "解決した値: " + StringifyOneLine(plain) : error);

			// 編集した値も反映される(まだ保存していない編集内容で解決する)
			model.SetComponentField(IdOf(model, VALUE_REF_PLAIN_NAME), "Spawner", "maxCount", JsonValue(8.0));
			JsonValue  edited;
			const bool editedOk = model.ResolveReferenceComponents(IdOf(model, VALUE_REF_PLAIN_NAME), edited, &error);
			Report(results, name + " 編集内容", editedOk && edited["Spawner"]["maxCount"].AsDouble() == 8.0,
				editedOk ? "解決した値: " + StringifyOneLine(edited) : error);

			// 参照ノードでない・無い ID は false
			JsonValue  none;
			const bool notRef = !model.ResolveReferenceComponents(IdOf(model, "Inline"), none, &error)
				&& !model.ResolveReferenceComponents(99999, none, nullptr);
			Report(results, name + " 参照ノードでない", notRef, "true を返した");
		}

		// 直接の参照先が無い → false で、error に理由が入る。
		// 読めないファイルの ParseFile はアセットパスの候補を探すときに Engine を引くので、その間だけ Engine を作る(T8 と同じ)
		{
			const bool engineCreatedHere = !aq::Engine::IsCreated();
			if (engineCreatedHere) aq::Engine::Create();
			aq::level::LevelEditModel model;
			model.FromJson(MakeReferenceLevelJson("NoSuchDirectory/NoSuch.prefab.json"));
			JsonValue   out;
			std::string error;
			const bool  failed = !model.ResolveReferenceComponents(IdOf(model, "R"), out, &error);
			Report(results, name + " 参照先が無い", failed && !error.empty(), failed ? "error が空" : "true を返した");
			if (engineCreatedHere) aq::Engine::Release();
		}

		// コンポーネントを持たない Prefab → true で空のオブジェクト
		{
			std::error_code ec;
			const fs::path  emptyPath = fs::temp_directory_path(ec) / "ReflectionTest_T11_Empty.prefab.json";
			JsonValue       emptyPrefab = JsonValue::MakeObject();
			emptyPrefab.Set("name", JsonValue(std::string("Empty")));
			if (!aq::util::JsonSerializer::WriteFile(emptyPath.string().c_str(), emptyPrefab)) {
				Report(results, name + " コンポーネントを持たない Prefab", false, "一時ファイルを書けない: " + emptyPath.string());
			} else {
				aq::level::LevelEditModel model;
				model.FromJson(MakeReferenceLevelJson(emptyPath.generic_string()));
				JsonValue   out;
				std::string error;
				const bool  ok = model.ResolveReferenceComponents(IdOf(model, "R"), out, &error);
				Report(results, name + " コンポーネントを持たない Prefab", ok && out.IsObject() && out.GetObject().empty(),
					ok ? "解決した値: " + StringifyOneLine(out) : error);
			}
			fs::remove(emptyPath, ec);
		}
	}


	/** T11 (f): AddComponent / RemoveComponent(Transform は消せない、参照ノードは false) */
	void RunValueAddRemoveTest(TestResults& results)
	{
		const std::string name = "T11 (f) AddComponent / RemoveComponent";
		aq::level::LevelEditModel model;
		if (!LoadValueTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }

		const uint32_t  idChild      = IdOf(model, "InlineChild");   // Transform と Spawner を持つ実体ノード
		const JsonValue beforeChild  = NodeJsonOf(model, "InlineChild");

		// 足す: 既定値 / JSON 付き。既に持つ・未登録は false
		const bool addedDefault  = model.AddComponent(idChild, "AudioListener");
		const bool addedAgain    = model.AddComponent(idChild, "AudioListener");
		const JsonValue audioJson = aq::util::JsonParser::ParseString(R"({"volume":0.25})");
		const bool addedWithJson = model.AddComponent(idChild, "AudioSource", &audioJson);
		const bool addedUnknown  = model.AddComponent(idChild, "NoSuchType");
		const JsonValue added    = NodeJsonOf(model, "InlineChild");
		const bool addedOk = addedDefault && !addedAgain && addedWithJson && !addedUnknown
			&& added["components"].Contains("AudioListener")
			&& added["components"]["AudioSource"]["volume"].AsDouble() == 0.25
			&& added["components"].GetObject().size() == beforeChild["components"].GetObject().size() + 2;
		Report(results, name + " 足す", addedOk, "足した後: " + StringifyOneLine(added));

		// 消す: Transform(addable == false)は消せない。持っていない型・未登録も false
		const JsonValue beforeRemove = NodeJsonOf(model, "InlineChild");
		const bool removedTransform = model.RemoveComponent(idChild, "Transform");
		const bool removedUnknown   = model.RemoveComponent(idChild, "NoSuchType");
		const bool removedMissing   = model.RemoveComponent(IdOf(model, "Inline"), "Spawner");
		Report(results, name + " 消せない型", !removedTransform && !removedUnknown && !removedMissing
			&& JsonEqualsExact(beforeRemove, NodeJsonOf(model, "InlineChild")), "消せるはずのない型が消えた / モデルが変わった");

		// 消す: 外す前の値が outJson に入る。2 回目は false
		JsonValue  removedJson;
		const bool removed      = model.RemoveComponent(idChild, "Spawner", &removedJson);
		const bool removedAgain = model.RemoveComponent(idChild, "Spawner");
		const JsonValue afterRemove = NodeJsonOf(model, "InlineChild");
		const bool removeOk = removed && !removedAgain && JsonEqualsExact(removedJson, beforeRemove["components"]["Spawner"])
			&& !afterRemove["components"].Contains("Spawner") && afterRemove["components"].Contains("Transform");
		Report(results, name + " 消す", removeOk, "外した値: " + StringifyOneLine(removedJson));

		// 参照ノードは足せも消せもない(モデルは変わらない)
		const JsonValue beforeRef  = model.ToJson();
		const bool refAdd    = model.AddComponent(IdOf(model, VALUE_REF_PLAIN_NAME), "AudioSource");
		const bool refRemove = model.RemoveComponent(IdOf(model, VALUE_REF_FULL_NAME), "Spawner");
		Report(results, name + " 参照ノード", !refAdd && !refRemove && JsonEqualsExact(beforeRef, model.ToJson()),
			"参照ノードの追加・削除が通った / モデルが変わった");
	}


	/** T11 (h): 失敗する SetComponentField は false を返し、モデルを変えない */
	void RunValueRejectTest(TestResults& results)
	{
		const std::string name = "T11 (h) 失敗はモデルを変えない";
		aq::level::LevelEditModel model;
		if (!LoadValueTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }

		const JsonValue original = model.ToJson();
		struct Case
		{
			const char* label;
			bool        result;
		};
		const Case cases[] = {
			{ "未登録の型",                     model.SetComponentField(IdOf(model, "Inline"), "NoSuchType", "x", JsonValue(1.0)) },
			{ "実体ノードが持たない型",         model.SetComponentField(IdOf(model, "Inline"), "Spawner", "interval", JsonValue(1.0)) },
			{ "参照先から除かれた型",           model.SetComponentField(IdOf(model, VALUE_REF_FULL_NAME), "AudioListener", "x", JsonValue(1.0)) },
			{ "参照先に無い型",                 model.SetComponentField(IdOf(model, VALUE_REF_PLAIN_NAME), "AudioSource", "volume", JsonValue(0.1)) },
			{ "無い ID",                        model.SetComponentField(99999, "Transform", "position", JsonValue(1.0)) },
		};
		std::string accepted;
		for (const Case& c : cases) {
			if (c.result) accepted += std::string(accepted.empty() ? "" : ", ") + c.label;
		}
		Report(results, name + " false", accepted.empty(), "通ってしまった: " + accepted);
		Report(results, name + " 変わらない", JsonEqualsExact(original, model.ToJson()), "ToJson が元と違う");

		// 直接の参照先が無い参照ノード
		aq::level::LevelEditModel missing;
		missing.FromJson(MakeReferenceLevelJson("NoSuchDirectory/NoSuch.prefab.json"));
		const JsonValue missingOriginal = missing.ToJson();
		const bool      missingSet      = missing.SetComponentField(IdOf(missing, "R"), "Spawner", "maxCount", JsonValue(1.0));
		Report(results, name + " 参照先が無い", !missingSet && JsonEqualsExact(missingOriginal, missing.ToJson()),
			"参照先が無いのに通った / モデルが変わった");
	}


	/**
	 * T11 値の操作((a)〜(f)と(h)。(g)は Engine を作る T8 の環境の中で行う)
	 *
	 * LevelEditModel のコンポーネントの値・追加・削除と参照ノードの解決を、画面も Engine も作らずに試す
	 * (TestData の Level と Prefab を読む)。
	 */
	void RunValueEditTests(TestResults& results)
	{
		RunValueEntityTest(results);
		RunValueReferenceNewOverrideTest(results);
		RunValueReferenceExistingOverrideTest(results);
		RunValueRebaseTest(results);
		RunValueRevertTest(results);
		RunValueResolveTest(results);
		RunValueAddRemoveTest(results);
		RunValueRejectTest(results);
	}


	/** 1 試験の結果を出す。説明は失敗したときだけ出す */
	void ReportOnFailure(TestResults& results, const std::string& testName, const bool passed, const std::string& detail)
	{
		Report(results, testName, passed, passed ? std::string() : detail);
	}


	/**
	 * T13 (e) で使うテスト用のコマンド
	 *
	 * モデルに触れずに、Execute / Undo の成否だけを決められる。
	 * failUndo なら Undo が false、failRedo なら 2 回目以降の Execute(やり直し)が false を返す。
	 */
	class HistoryTestCommand final : public editor::IEditorCommand
	{
	private:
		/** 失敗させる操作 */
		bool failUndo_;
		bool failRedo_;

		/** Execute を呼ばれた回数 */
		uint32_t executeCount_ = 0;


	public:
		HistoryTestCommand(const bool failUndo, const bool failRedo)
			: failUndo_(failUndo)
			, failRedo_(failRedo)
		{
		}

		bool Execute(aq::level::LevelEditModel& model) override
		{
			(void)model;
			++executeCount_;
			return !(failRedo_ && executeCount_ > 1);
		}

		bool Undo(aq::level::LevelEditModel& model) override
		{
			(void)model;
			return !failUndo_;
		}

		const char* GetName() const override { return "History Test"; }
	};


	/** 成功するテスト用のコマンドを 1 つ実行して履歴に積む */
	void PushHistoryTestCommand(editor::CommandHistory& history, aq::level::LevelEditModel& model,
	                            const bool failUndo = false, const bool failRedo = false)
	{
		auto command = std::make_unique<HistoryTestCommand>(failUndo, failRedo);
		command->Execute(model);
		history.Push(std::move(command));
	}


	/** ノードのコンポーネントの型の並び(ToJson の components はオブジェクトで並びが出ないので、編集ノードから直接取る) */
	std::vector<size_t> ComponentTypeOrder(const aq::level::LevelEditModel& model, const uint32_t id)
	{
		std::vector<size_t> order;
		if (const PrefabEditNode* node = model.FindNode(id)) {
			for (const PrefabEditComponent& component : node->components) {
				order.push_back(component.data.Type().GetHash());
			}
		}
		return order;
	}


	/** フィールドの今の値を double で返す(取れなければ NaN) */
	double FieldAsDouble(const aq::level::LevelEditModel& model, const uint32_t id, const char* typeName, const char* key)
	{
		JsonValue value;
		if (!model.GetComponentField(id, typeName, key, value) || !value.IsNumber()) return std::nan("");
		return value.AsDouble();
	}


	/**
	 * コマンド 1 つで Execute → Undo → Redo(Execute をもう一度)を行い、ToJson が
	 * 「変わる → 元と一致 → 実行後と一致」になるかを確かめる(比較は JsonEqualsExact)。
	 * expectedOutline が空でなければ、実行後のノードの並びも確かめる
	 */
	void CheckUndoRedo(TestResults& results, const std::string& name, aq::level::LevelEditModel& model,
	                   editor::IEditorCommand& command, const std::string& expectedOutline = std::string())
	{
		const JsonValue original = model.ToJson();

		const bool      executed     = command.Execute(model);
		const JsonValue executedJson = model.ToJson();
		const bool      changed      = !JsonEqualsExact(original, executedJson);
		Report(results, name + " Execute", executed && changed,
			executed && changed ? std::string() : (executed ? "ToJson が変わらない" : "false を返した"));
		if (!expectedOutline.empty()) {
			ReportOutline(results, name + " 実行後の並び", model, expectedOutline);
		}

		const bool      undone     = command.Undo(model);
		const JsonValue undoneJson = model.ToJson();
		const bool      restored   = JsonEqualsExact(original, undoneJson);
		Report(results, name + " Undo", undone && restored,
			undone && restored ? std::string() : (undone ? "元と違う: " + StringifyOneLine(undoneJson) : std::string("false を返した")));

		const bool      redone     = command.Execute(model);
		const JsonValue redoneJson = model.ToJson();
		const bool      again      = JsonEqualsExact(executedJson, redoneJson);
		Report(results, name + " Redo", redone && again,
			redone && again ? std::string() : (redone ? "実行後と違う: " + StringifyOneLine(redoneJson) : std::string("false を返した")));
	}


	/** T13 (a): ノードの作成・削除・移動(別の親・同じ列の前へ・同じ列の後ろへ)・名前の変更 */
	void RunUndoRedoNodeTest(TestResults& results)
	{
		const std::string name = "T13 (a)";

		// 作成: やり直しで同じノード(同じ ID)が同じ位置に戻る
		{
			aq::level::LevelEditModel model;
			if (!LoadStructureTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			editor::CreateNodeCommand command(aq::level::NodeParent{ IdOf(model, "A"), -1 }, 1, "New");
			CheckUndoRedo(results, name + " CreateNode", model, command, "A(A1(A1a),New,A2),B,Ref|[Inline:S1][file:Other.level.json]");

			// CheckUndoRedo の後はやり直した状態。もう一度取り消してやり直し、ID が変わらないかを見る
			const uint32_t createdId = command.GetCreatedId();
			const bool     undone    = command.Undo(model) && model.FindNode(createdId) == nullptr;
			const bool     redone    = command.Execute(model);
			const bool     sameId    = undone && redone && createdId != 0 && command.GetCreatedId() == createdId
				&& model.FindNode(createdId) != nullptr && model.FindNode(createdId)->name == "New";
			Report(results, name + " CreateNode やり直しで ID を保つ", sameId, sameId ? std::string() : "やり直した後に同じ ID で引けない");
		}

		// 削除: 取り消しで子孫の ID も元に戻る
		{
			aq::level::LevelEditModel model;
			if (!LoadStructureTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			const uint32_t idA   = IdOf(model, "A");
			const uint32_t idA1a = IdOf(model, "A1a");
			editor::DeleteNodeCommand command(idA);
			const JsonValue original = model.ToJson();
			command.Execute(model);
			const bool undone  = command.Undo(model);
			const bool idsKept = undone && JsonEqualsExact(original, model.ToJson())
				&& model.FindNode(idA1a) != nullptr && model.FindNode(idA1a)->name == "A1a";
			Report(results, name + " DeleteNode 取り消しで子孫の ID を保つ", idsKept, idsKept ? std::string() : "取り消した後に子孫が同じ ID で引けない");
		}
		{
			aq::level::LevelEditModel model;
			if (!LoadStructureTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			editor::DeleteNodeCommand command(IdOf(model, "A"));
			CheckUndoRedo(results, name + " DeleteNode", model, command, "B,Ref|[Inline:S1][file:Other.level.json]");
		}

		// 移動: 別の親へ
		{
			aq::level::LevelEditModel model;
			if (!LoadStructureTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			editor::MoveNodeCommand command(IdOf(model, "B"), aq::level::NodeParent{ IdOf(model, "A"), -1 }, STRUCTURE_APPEND);
			CheckUndoRedo(results, name + " MoveNode 別の親", model, command, "A(A1(A1a),A2,B),Ref|[Inline:S1][file:Other.level.json]");
		}

		// 移動: 同じ列の前へ([A, B, Ref] の B を 0 へ)
		{
			aq::level::LevelEditModel model;
			if (!LoadStructureTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			editor::MoveNodeCommand command(IdOf(model, "B"), aq::level::NodeParent{ 0, -1 }, 0);
			CheckUndoRedo(results, name + " MoveNode 同じ列の前へ", model, command, "B,A(A1(A1a),A2),Ref|[Inline:S1][file:Other.level.json]");
		}

		// 移動: 同じ列の後ろへ([A, B, Ref] の A を、取り外した後の添字 2 へ)
		{
			aq::level::LevelEditModel model;
			if (!LoadStructureTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			editor::MoveNodeCommand command(IdOf(model, "A"), aq::level::NodeParent{ 0, -1 }, 2);
			CheckUndoRedo(results, name + " MoveNode 同じ列の後ろへ", model, command, "B,Ref,A(A1(A1a),A2)|[Inline:S1][file:Other.level.json]");
		}

		// 名前の変更: 変更前はコンストラクタの値ではなく、実行の時点のモデルから取る
		{
			aq::level::LevelEditModel model;
			if (!LoadStructureTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			editor::RenameNodeCommand command(IdOf(model, "B"), "NotTheOldName", "B2");
			CheckUndoRedo(results, name + " RenameNode", model, command, "A(A1(A1a),A2),B2,Ref|[Inline:S1][file:Other.level.json]");
		}
	}


	/** T13 (a): フィールドの変更・コンポーネントの追加と削除(削除は先頭と中ほどで、型の並びまで戻る) */
	void RunUndoRedoComponentTest(TestResults& results)
	{
		const std::string name = "T13 (a)";

		// フィールドの変更(実体ノード)
		{
			aq::level::LevelEditModel model;
			if (!LoadValueTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			editor::SetFieldCommand command(IdOf(model, "InlineChild"), "Spawner", "interval", JsonValue(3.0));
			CheckUndoRedo(results, name + " SetField", model, command);
		}

		// コンポーネントの追加
		{
			aq::level::LevelEditModel model;
			if (!LoadValueTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			editor::AddComponentCommand command(IdOf(model, "InlineChild"), "AudioListener");
			CheckUndoRedo(results, name + " AddComponent", model, command);
		}

		// コンポーネントの削除。並びを決めたノード(AudioListener, Transform, AudioSource, Spawner)を置いて、先頭と中ほどを外す
		struct RemoveCase
		{
			const char* label;
			const char* typeName;
		};
		const RemoveCase cases[] = {
			{ "先頭",   "AudioListener" },
			{ "中ほど", "AudioSource" },
		};
		for (const RemoveCase& c : cases) {
			const std::string caseName = name + " RemoveComponent " + c.label;

			aq::level::LevelEditModel model;
			if (!LoadStructureTestModel(model)) { Report(results, caseName, false, "試験用 Level を読み込めない"); return; }
			auto node  = std::make_unique<PrefabEditNode>();
			node->name = "Ordered";
			AddEditComponent(*node, "AudioListener");
			AddEditComponent(*node, "Transform");
			PatchEditComponent(AddEditComponent(*node, "AudioSource"), R"({"volume":0.25,"loop":true})");
			AddEditComponent(*node, "Spawner");
			const uint32_t id = model.InsertNode(aq::level::NodeParent{ 0, -1 }, STRUCTURE_APPEND, std::move(node));
			if (id == 0) { Report(results, caseName, false, "ノードを置けない"); continue; }

			const std::vector<size_t> originalOrder = ComponentTypeOrder(model, id);
			editor::RemoveComponentCommand command(id, c.typeName);
			CheckUndoRedo(results, caseName, model, command);

			// CheckUndoRedo の後はやり直した状態。取り消して、型の並びが元と一致するかを見る
			const bool undone  = command.Undo(model);
			const bool ordered = undone && ComponentTypeOrder(model, id) == originalOrder;
			Report(results, caseName + " 型の並び", ordered, ordered ? std::string() : "取り消した後のコンポーネントの並びが元と違う");
		}
	}


	/** T13 (b): 子のフィールドを変える → 親を削除 → 削除を取り消す → 子の変更を取り消す で、子の値と ToJson が元に戻る */
	void RunUndoRedoDescendantTest(TestResults& results)
	{
		const std::string name = "T13 (b) 削除の取り消しの後の子の取り消し";
		aq::level::LevelEditModel model;
		if (!LoadValueTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }

		const uint32_t  idChild       = IdOf(model, "InlineChild");
		const uint32_t  idParent      = IdOf(model, "Inline");
		const JsonValue original      = model.ToJson();
		const double    originalValue = FieldAsDouble(model, idChild, "Spawner", "interval");

		editor::CommandHistory history;
		auto setField     = std::make_unique<editor::SetFieldCommand>(idChild, "Spawner", "interval", JsonValue(3.0));
		auto deleteParent = std::make_unique<editor::DeleteNodeCommand>(idParent);
		const bool executed = setField->Execute(model) && FieldAsDouble(model, idChild, "Spawner", "interval") == 3.0;
		history.Push(std::move(setField));
		const bool deleted = deleteParent->Execute(model) && model.FindNode(idChild) == nullptr;
		history.Push(std::move(deleteParent));
		ReportOnFailure(results, name + " 実行", executed && deleted, "値の変更か親の削除ができない");

		const bool undoneDelete = history.Undo(model) && model.FindNode(idChild) != nullptr;
		const bool undoneField  = history.Undo(model);
		const double value      = FieldAsDouble(model, idChild, "Spawner", "interval");
		ReportOnFailure(results, name + " 子の値", undoneDelete && undoneField && value == originalValue,
			"取り消した後の値: " + std::to_string(value) + " / 元: " + std::to_string(originalValue));
		const JsonValue after = model.ToJson();
		const bool      same  = JsonEqualsExact(original, after);
		ReportOnFailure(results, name + " ToJson", same, same ? std::string() : "元と違う: " + StringifyOneLine(after));
	}


	/** T13 (c): 参照ノードの値を変えて取り消すと、ToJson が元と一字一句一致する(override に無いキーは残らない) */
	void RunUndoRedoReferenceTest(TestResults& results)
	{
		const std::string name = "T13 (c) 参照ノード";

		struct ReferenceCase
		{
			const char* label;
			const char* nodeName;
			const char* typeName;
			const char* key;
			const char* valueText;
		};
		const ReferenceCase cases[] = {
			{ "override の無いコンポーネント", VALUE_REF_PLAIN_NAME, "Spawner",   "interval", "2" },
			{ "override に無いキー",           VALUE_REF_FULL_NAME,  "Transform", "scale",    "[2,2,2]" },
			{ "override にあるキー",           VALUE_REF_FULL_NAME,  "Spawner",   "interval", "7" },
		};
		for (const ReferenceCase& c : cases) {
			aq::level::LevelEditModel model;
			if (!LoadValueTestModel(model)) { ReportOnFailure(results, name, false, "試験用 Level を読み込めない"); return; }
			editor::SetFieldCommand command(IdOf(model, c.nodeName), c.typeName, c.key, aq::util::JsonParser::ParseString(c.valueText));
			CheckUndoRedo(results, name + " " + c.label, model, command);
		}
	}


	/** T13 (d): 同じキーへの SetField を 2 つ続けて実行し、逆順に取り消すと元に戻る(変更前を実行の時点で取る) */
	void RunUndoRedoSameKeyTest(TestResults& results)
	{
		const std::string name = "T13 (d) 同じキーへの 2 回の変更";

		struct SameKeyCase
		{
			const char* label;
			const char* nodeName;
			const char* typeName;
			const char* key;
			double      first;
			double      second;
		};
		const SameKeyCase cases[] = {
			{ "実体ノード", "InlineChild",        "Spawner", "interval", 3.0, 4.0 },
			{ "参照ノード", VALUE_REF_PLAIN_NAME, "Spawner", "maxCount", 5.0, 7.0 },
		};
		for (const SameKeyCase& c : cases) {
			const std::string caseName = name + " " + c.label;
			aq::level::LevelEditModel model;
			if (!LoadValueTestModel(model)) { ReportOnFailure(results, caseName, false, "試験用 Level を読み込めない"); return; }

			const uint32_t  id            = IdOf(model, c.nodeName);
			const JsonValue original      = model.ToJson();
			const double    originalValue = FieldAsDouble(model, id, c.typeName, c.key);

			// インスペクターが同じフレームに 2 回積んだときと同じく、2 つとも作ってから順に実行する
			editor::SetFieldCommand first(id, c.typeName, c.key, JsonValue(c.first));
			editor::SetFieldCommand second(id, c.typeName, c.key, JsonValue(c.second));
			const bool executed = first.Execute(model) && second.Execute(model)
				&& FieldAsDouble(model, id, c.typeName, c.key) == c.second;
			ReportOnFailure(results, caseName + " 実行", executed, "実行できない / 値が違う");

			const bool   undoneSecond = second.Undo(model);
			const double middle       = FieldAsDouble(model, id, c.typeName, c.key);
			ReportOnFailure(results, caseName + " 2 つ目の取り消し", undoneSecond && middle == c.first,
				"取り消した後の値: " + std::to_string(middle) + " / 期待: " + std::to_string(c.first));

			const bool   undoneFirst = first.Undo(model);
			const double restored    = FieldAsDouble(model, id, c.typeName, c.key);
			const bool   same        = JsonEqualsExact(original, model.ToJson());
			ReportOnFailure(results, caseName + " 1 つ目の取り消し", undoneFirst && restored == originalValue && same,
				"取り消した後の値: " + std::to_string(restored) + " / 元: " + std::to_string(originalValue)
				+ (same ? std::string() : " / ToJson が元と違う"));
		}
	}


	/** T13 (e): CommandHistory の列の扱いと、保存の印 */
	void RunCommandHistoryTest(TestResults& results)
	{
		const std::string         name = "T13 (e) CommandHistory";
		aq::level::LevelEditModel model;

		// Push で Redo の列が消える
		{
			editor::CommandHistory history;
			const bool empty = !history.CanUndo() && !history.CanRedo() && history.GetUndoName() == nullptr && history.GetRedoName() == nullptr;
			PushHistoryTestCommand(history, model);
			PushHistoryTestCommand(history, model);
			const bool undone   = history.Undo(model);
			const bool hasRedo  = history.CanRedo() && history.GetRedoCount() == 1 && history.GetRedoName() != nullptr
				&& std::string(history.GetRedoName()) == "History Test";
			PushHistoryTestCommand(history, model);
			const bool redoGone = !history.CanRedo() && history.GetRedoCount() == 0 && history.GetUndoCount() == 2;
			ReportOnFailure(results, name + " Push で Redo が消える", empty && undone && hasRedo && redoGone,
				"undo=" + std::to_string(history.GetUndoCount()) + " redo=" + std::to_string(history.GetRedoCount()));
		}

		// 上限を超えたら古いものから消える
		{
			editor::CommandHistory history;
			for (size_t i = 0; i < editor::CommandHistory::MAX_ENTRIES + 10; ++i) {
				PushHistoryTestCommand(history, model);
			}
			const bool capped = history.GetUndoCount() == editor::CommandHistory::MAX_ENTRIES;
			size_t undoCount = 0;
			while (history.Undo(model)) ++undoCount;
			ReportOnFailure(results, name + " 上限", capped && undoCount == editor::CommandHistory::MAX_ENTRIES && !history.CanUndo(),
				"積んだ後 " + std::to_string(editor::CommandHistory::MAX_ENTRIES) + " 件のはずが取り消せたのは " + std::to_string(undoCount) + " 件");
		}

		// 保存の印: 保存 → Undo で dirty → Redo で dirty でない → Undo して新しいコマンドで以後ずっと dirty
		{
			editor::CommandHistory history;
			const bool cleanAtStart = history.IsAtSavedState();
			PushHistoryTestCommand(history, model);
			const bool dirtyAfterPush = !history.IsAtSavedState();
			history.MarkSaved();
			const bool cleanAfterSave = history.IsAtSavedState();
			history.Undo(model);
			const bool dirtyAfterUndo = !history.IsAtSavedState();
			history.Redo(model);
			const bool cleanAfterRedo = history.IsAtSavedState();
			history.Undo(model);
			PushHistoryTestCommand(history, model);
			bool alwaysDirty = !history.IsAtSavedState();
			history.Undo(model);
			alwaysDirty = alwaysDirty && !history.IsAtSavedState();
			history.Redo(model);
			alwaysDirty = alwaysDirty && !history.IsAtSavedState();
			ReportOnFailure(results, name + " 保存の印", cleanAtStart && dirtyAfterPush && cleanAfterSave && dirtyAfterUndo && cleanAfterRedo && alwaysDirty,
				std::string("start ") + (cleanAtStart ? "clean" : "dirty") + " / push " + (dirtyAfterPush ? "dirty" : "clean")
				+ " / save " + (cleanAfterSave ? "clean" : "dirty") + " / undo " + (dirtyAfterUndo ? "dirty" : "clean")
				+ " / redo " + (cleanAfterRedo ? "clean" : "dirty") + " / 新しいコマンドの後 " + (alwaysDirty ? "dirty" : "clean"));
		}

		// 保存済みの空から上限 + 1 回積んで上限回取り消しても、捨てた項目の後の状態なので dirty のまま
		{
			editor::CommandHistory history;
			history.MarkCleanEmpty();
			for (size_t i = 0; i < editor::CommandHistory::MAX_ENTRIES + 1; ++i) {
				PushHistoryTestCommand(history, model);
			}
			for (size_t i = 0; i < editor::CommandHistory::MAX_ENTRIES; ++i) {
				history.Undo(model);
			}
			ReportOnFailure(results, name + " 上限で捨てた後の保存の印", !history.CanUndo() && !history.IsAtSavedState(),
				"上限 + 1 回積んで上限回取り消したら、保存済みの状態と一致した");
		}

		// 失敗する Undo は false を返し、履歴が空になり、保存の印は一致しなくなる
		{
			editor::CommandHistory history;
			PushHistoryTestCommand(history, model);
			PushHistoryTestCommand(history, model, true, false);
			history.MarkSaved();
			const bool failed = !history.Undo(model);
			ReportOnFailure(results, name + " Undo の失敗", failed && !history.CanUndo() && !history.CanRedo() && !history.IsAtSavedState(),
				"undo=" + std::to_string(history.GetUndoCount()) + " redo=" + std::to_string(history.GetRedoCount()));
		}

		// 失敗する Redo も同じ
		{
			editor::CommandHistory history;
			PushHistoryTestCommand(history, model);
			PushHistoryTestCommand(history, model, false, true);
			history.Undo(model);
			const bool failed = !history.Redo(model);
			ReportOnFailure(results, name + " Redo の失敗", failed && !history.CanUndo() && !history.CanRedo() && !history.IsAtSavedState(),
				"undo=" + std::to_string(history.GetUndoCount()) + " redo=" + std::to_string(history.GetRedoCount()));
		}
	}


	/**
	 * T13 Undo / Redo
	 *
	 * Editor のコマンド(Commands/)と CommandHistory を直接コンパイルして、T10 / T11 の試験用 Level で
	 * 取り消しとやり直しを試す。画面も Engine も作らない。
	 */
	void RunUndoRedoTests(TestResults& results)
	{
		RunUndoRedoNodeTest(results);
		RunUndoRedoComponentTest(results);
		RunUndoRedoDescendantTest(results);
		RunUndoRedoReferenceTest(results);
		RunUndoRedoSameKeyTest(results);
		RunCommandHistoryTest(results);
	}
#endif


	/** T12 (a): ExtractLeadingComments が、ルートの値より前の // の行と空行だけを LF にそろえて返す */
	void RunLeadingCommentExtractTest(TestResults& results)
	{
		const std::string name = "T12 (a) ExtractLeadingComments";
		struct Case
		{
			const char* label;
			std::string text;
			std::string expected;
		};
		const Case cases[] = {
			{ "コメント 2 行",       "// a\n// b\n{\"x\": 1}\n",                       "// a\n// b\n" },
			{ "CRLF",               "// a\r\n// b\r\n{\"x\": 1}\r\n",                 "// a\n// b\n" },
			{ "BOM",                "\xEF\xBB\xBF// a\n{}",                           "// a\n" },
			{ "途中の空行を保つ",     "// a\n\n// b\n{}",                              "// a\n\n// b\n" },
			{ "後ろの空行は落とす",   "// a\n\n\n{}",                                  "// a\n" },
			{ "字下げしたコメント",   "  // a\n{}",                                    "  // a\n" },
			{ "コメントなし",         "{\"x\": 1}",                                    "" },
			{ "空行だけ",             "\n\n{}",                                        "" },
			{ "値の中のコメントは含まない", "{\n  // inner\n  \"x\": 1\n}",              "" },
			{ "ファイルの終わりまでコメント", "// a\n// b",                              "// a\n// b\n" },
		};
		for (const Case& c : cases) {
			const std::string actual = aq::util::JsonParser::ExtractLeadingComments(c.text);
			Report(results, name + " " + c.label, actual == c.expected,
				"期待 [" + c.expected + "] / 実際 [" + actual + "]");
		}
	}


#ifdef AQ_DEBUG_IMGUI
	/** ファイルの中身を全部読む(読めなければ空) */
	std::string ReadWholeFile(const std::string& path)
	{
		std::ifstream ifs(path, std::ios::binary);
		if (!ifs.is_open()) return std::string();
		return std::string(std::istreambuf_iterator<char>(ifs), std::istreambuf_iterator<char>());
	}


	/**
	 * T12 (b): LevelEditModel が開いたファイルの先頭のコメントを保存で書き戻す。
	 * 値は今までどおり書き出され、新規の Level にはコメントが付かない
	 */
	void RunLeadingCommentSaveTest(TestResults& results)
	{
		namespace fs = std::filesystem;

		const std::string name      = "T12 (b) 先頭コメントの保存";
		const std::string levelPath = std::string(TEST_DATA_DIR) + "/" + OVERRIDE_TEST_LEVEL;
		const std::string expected  = aq::util::JsonParser::ExtractLeadingComments(ReadWholeFile(levelPath));
		if (expected.empty()) {
			Report(results, name, false, "試験用 Level に先頭のコメントが無い: " + levelPath);
			return;
		}

		std::error_code ec;
		const fs::path tempPath = fs::temp_directory_path(ec) / "ReflectionTest_T12.level.json";

		aq::level::LevelEditModel model;
		const bool loaded = model.LoadFile(levelPath);
		Report(results, name + " 読み込みで控える", loaded && model.GetLeadingComments() == expected,
			"控えた [" + model.GetLeadingComments() + "]");

		const bool saved   = loaded && model.SaveFile(tempPath.generic_string());
		const std::string written = ReadWholeFile(tempPath.string());
		const bool hasHeader = saved && written.compare(0, expected.size(), expected) == 0;
		Report(results, name + " 先頭に書き戻す", hasHeader, saved ? "書いたファイルの先頭: " + written.substr(0, 200) : "保存できない");

		// コメントの後ろは今までどおりの JSON(読み直して ToJson と一致する)
		const JsonValue reread = aq::util::JsonParser::ParseFile(tempPath.string().c_str());
		Report(results, name + " 値は変わらない", saved && JsonEqualsExact(reread, model.ToJson()),
			"読み直した値: " + StringifyOneLine(reread));

		// 読み直して保存し直してもコメントが増えない
		aq::level::LevelEditModel again;
		const bool reloaded = again.LoadFile(tempPath.generic_string()) && again.SaveFile(tempPath.generic_string());
		const std::string rewritten = ReadWholeFile(tempPath.string());
		Report(results, name + " 保存し直しても増えない", reloaded && rewritten == written,
			"1 回目と 2 回目で中身が違う");

		// 新規の Level にはコメントが付かない
		model.NewLevel();
		const bool newSaved = model.SaveFile(tempPath.generic_string());
		const std::string fresh = ReadWholeFile(tempPath.string());
		Report(results, name + " 新規は付かない", newSaved && !fresh.empty() && fresh[0] == '{',
			"新規の先頭: " + fresh.substr(0, 80));

		fs::remove(tempPath, ec);
	}
#endif

	using aq::level::LevelId;
	using aq::level::LevelLoadHandle;
	using aq::level::LevelManager;
	using aq::level::LevelMemberComponent;
	using aq::level::LevelRegistry;

	/** T8 の (c) / (d) で 1 フレームに作るエンティティ数 */
	static constexpr uint32_t T8_ASYNC_PER_FRAME  = 1;
	/** T8 で非同期ロードを最後まで進めるときの Tick の上限(無限ループ防止) */
	static constexpr int      T8_MAX_TICKS        = 64;
	/** T8 (f) で回すフレーム数と、1 フレームに出す要求の数 */
	static constexpr int      T8_PREVIEW_FRAMES   = 10;
	static constexpr int      T8_PREVIEW_REQUESTS = 10;


	/**
	 * T8 の試験用 Level の JSON(Transform だけ)
	 *
	 * @param entityCount      トップレベルの entity の数
	 * @param inlineChildCount 0 より大きければ、その数の entity を持つインラインのサブ Level を 1 つ足す(loadOnStart)
	 */
	JsonValue MakeSpawnTestLevelJson(const char* name, const int entityCount, const int inlineChildCount)
	{
		const auto makeEntities = [](const char* prefix, const int count)
			{
				JsonValue entities = JsonValue::MakeArray();
				for (int i = 0; i < count; ++i) {
					JsonValue components = JsonValue::MakeObject();
					components.Set("Transform", JsonValue::MakeObject());
					JsonValue entity = JsonValue::MakeObject();
					entity.Set("name", JsonValue(std::string(prefix) + std::to_string(i)));
					entity.Set("components", std::move(components));
					entities.PushBack(std::move(entity));
				}
				return entities;
			};

		JsonValue level = JsonValue::MakeObject();
		level.Set("name", JsonValue(std::string(name)));
		level.Set("entities", makeEntities("E", entityCount));
		if (inlineChildCount > 0) {
			JsonValue child = JsonValue::MakeObject();
			child.Set("name", JsonValue(std::string(name) + "_Child"));
			child.Set("entities", makeEntities("C", inlineChildCount));
			JsonValue sub = JsonValue::MakeObject();
			sub.Set("level", std::move(child));
			sub.Set("loadOnStart", JsonValue(true));
			JsonValue subLevels = JsonValue::MakeArray();
			subLevels.PushBack(std::move(sub));
			level.Set("subLevels", std::move(subLevels));
		}
		return level;
	}


	/** 試験用 Level を in-memory 登録する。登録できたら true */
	bool RegisterSpawnTestLevel(const std::string& key, const int entityCount, const int inlineChildCount)
	{
		const JsonValue json = MakeSpawnTestLevelJson(key.c_str(), entityCount, inlineChildCount);
		std::shared_ptr<const aq::level::LevelData> data = aq::level::LevelSerializer::FromJson(json);
		if (!data) return false;
		LevelRegistry::Get().Register(key, data);
		return LevelRegistry::Get().IsRegistered(key);
	}


	/** ワールドのエンティティ数(T8 のエンティティはすべて Transform を持つ) */
	uint32_t CountEntities()
	{
		uint32_t count = 0;
		aq::ecs::Foreach<aq::ecs::TransformComponent>([&count](const aq::ecs::Entity&, aq::ecs::TransformComponent*)
			{
				++count;
			});
		return count;
	}


	/** levelId の Level に属するエンティティ数 */
	uint32_t CountLevelEntities(const LevelId levelId)
	{
		uint32_t count = 0;
		aq::ecs::Foreach<LevelMemberComponent>([&count, levelId](const aq::ecs::Entity&, LevelMemberComponent* member)
			{
				if (member->levelId == levelId) ++count;
			});
		return count;
	}


	/** どのロード済み Level にも属さないエンティティ数 */
	uint32_t CountOrphanEntities()
	{
		uint32_t owned = 0;
		aq::ecs::Foreach<LevelMemberComponent>([&owned](const aq::ecs::Entity&, LevelMemberComponent* member)
			{
				if (LevelManager::Get().IsLoaded(member->levelId)) ++owned;
			});
		return CountEntities() - owned;
	}


	/** 次の試験の前に、全 Level をアンロードして破棄を確定し、取り消したロードを外す */
	void ResetSpawnTestWorld()
	{
		LevelManager::Get().UnloadAll();
		LevelManager::Get().Tick(0.0f);   // 取り消した(done の)非同期ロードを外す
		aq::ecs::EntityContext::Get().FlushPendingCommands();
	}


	/** 数の比較の詳細(「名前 実際 / 期待」) */
	std::string CountDetail(const char* label, const uint32_t actual, const uint32_t expected)
	{
		return std::string(label) + " " + std::to_string(actual) + " / 期待 " + std::to_string(expected);
	}


	/** T8 (a): Load 直後は IsSpawned が false、Flush の後は true */
	void RunSpawnedTest(TestResults& results)
	{
		const std::string name = "T8 (a) IsSpawned";
		const std::string key  = "<t8-a>";
		if (!RegisterSpawnTestLevel(key, 3, 1)) {
			Report(results, name, false, "試験用 Level を登録できない");
			return;
		}

		LevelManager& levelManager = LevelManager::Get();
		const LevelId levelId      = levelManager.Load(key);
		const bool    beforeFlush  = levelManager.IsSpawned(levelId);
		aq::ecs::EntityContext::Get().FlushPendingCommands();
		const bool     afterFlush  = levelManager.IsSpawned(levelId);
		const uint32_t count       = CountEntities();

		const bool passed = levelId.IsValid() && !beforeFlush && afterFlush && count == 4;
		Report(results, name, passed, passed ? std::string()
			: "Load 直後 " + std::string(beforeFlush ? "true" : "false") + " / Flush 後 " + (afterFlush ? "true" : "false")
			  + " / " + CountDetail("エンティティ数", count, 4));

		ResetSpawnTestWorld();
		LevelRegistry::Get().Unregister(key);
	}


	/** T8 (b): Load → Unload → Flush でエンティティが 1 つも作られない(同期ロードの不具合) */
	void RunUnloadBeforeFlushTest(TestResults& results)
	{
		const std::string name = "T8 (b) Load → Unload → Flush";
		const std::string key  = "<t8-b>";
		if (!RegisterSpawnTestLevel(key, 3, 1)) {
			Report(results, name, false, "試験用 Level を登録できない");
			return;
		}

		LevelManager& levelManager = LevelManager::Get();
		const LevelId levelId      = levelManager.Load(key);
		levelManager.Unload(levelId);
		aq::ecs::EntityContext::Get().FlushPendingCommands();
		const uint32_t count = CountEntities();

		const bool passed = levelId.IsValid() && count == 0 && !levelManager.IsSpawned(levelId);
		Report(results, name, passed, passed ? std::string() : CountDetail("エンティティ数", count, 0));

		ResetSpawnTestWorld();
		LevelRegistry::Get().Unregister(key);
	}


	/** T8 (c): LoadAsync を 2 フレーム進めて根を Unload すると取り消され、以後エンティティが増えず、所属の無いものも残らない */
	void RunCancelRootAsyncTest(TestResults& results)
	{
		const std::string name = "T8 (c) LoadAsync 中に根を Unload";
		const std::string key  = "<t8-c>";
		if (!RegisterSpawnTestLevel(key, 4, 2)) {
			Report(results, name, false, "試験用 Level を登録できない");
			return;
		}

		LevelManager&           levelManager = LevelManager::Get();
		aq::ecs::EntityContext& ctx          = aq::ecs::EntityContext::Get();
		const LevelLoadHandle   handle       = levelManager.LoadAsync(key, LevelId(), T8_ASYNC_PER_FRAME);
		levelManager.Tick(0.0f);
		levelManager.Tick(0.0f);
		const uint32_t builtBeforeUnload = CountEntities();

		levelManager.Unload(handle.GetLevelId());
		const bool cancelled = handle.IsCancelled();
		const bool done      = handle.IsDone();
		ctx.FlushPendingCommands();
		const uint32_t afterUnload = CountEntities();

		for (int i = 0; i < T8_MAX_TICKS; ++i) {
			levelManager.Tick(0.0f);
		}
		ctx.FlushPendingCommands();
		const uint32_t afterTicks = CountEntities();
		const uint32_t orphans    = CountOrphanEntities();
		const size_t   active     = levelManager.GetActiveAsyncCount();

		const bool passed = handle.IsValid() && builtBeforeUnload == 2 && cancelled && done
			&& afterUnload == 0 && afterTicks == 0 && orphans == 0 && active == 0;
		Report(results, name, passed, passed ? std::string()
			: CountDetail("Unload 前", builtBeforeUnload, 2)
			  + " / IsCancelled " + (cancelled ? "true" : "false") + " / IsDone " + (done ? "true" : "false")
			  + " / " + CountDetail("Unload 後", afterUnload, 0) + " / " + CountDetail("Tick 後", afterTicks, 0)
			  + " / " + CountDetail("所属なし", orphans, 0) + " / 残りのロード " + std::to_string(active));

		ResetSpawnTestWorld();
		LevelRegistry::Get().Unregister(key);
	}


	/** T8 (d): LoadAsync 中に子のサブ Level だけを Unload すると、子は作られず、親は最後まで作られる */
	void RunCancelChildAsyncTest(TestResults& results)
	{
		const std::string name = "T8 (d) LoadAsync 中に子だけを Unload";
		const std::string key  = "<t8-d>";
		if (!RegisterSpawnTestLevel(key, 2, 2)) {
			Report(results, name, false, "試験用 Level を登録できない");
			return;
		}

		LevelManager&           levelManager = LevelManager::Get();
		aq::ecs::EntityContext& ctx          = aq::ecs::EntityContext::Get();
		const LevelLoadHandle   handle       = levelManager.LoadAsync(key, LevelId(), T8_ASYNC_PER_FRAME);
		const LevelId           rootId       = handle.GetLevelId();
		// インラインのサブ Level は "<inline>" で登録される。前の試験の Level は ResetSpawnTestWorld で外してあるので、これだけが当たる
		const LevelId           childId      = levelManager.Find("<inline>");

		// ジョブは親 E0, E1 → 子 C0, C1 の順。親を 1 つ作ったところで子だけを外す
		levelManager.Tick(0.0f);
		levelManager.Unload(childId);
		for (int i = 0; i < T8_MAX_TICKS && !handle.IsDone(); ++i) {
			levelManager.Tick(0.0f);
		}
		ctx.FlushPendingCommands();

		const uint32_t rootCount  = CountLevelEntities(rootId);
		const uint32_t childCount = CountLevelEntities(childId);
		const uint32_t total      = CountEntities();
		const bool     done       = handle.IsDone();
		const bool     cancelled  = handle.IsCancelled();

		const bool passed = handle.IsValid() && childId.IsValid() && rootCount == 2 && childCount == 0 && total == 2
			&& done && !cancelled && handle.Built() == handle.Total();
		Report(results, name, passed, passed ? std::string()
			: CountDetail("親", rootCount, 2) + " / " + CountDetail("子", childCount, 0) + " / " + CountDetail("全体", total, 2)
			  + " / IsDone " + (done ? "true" : "false") + " / IsCancelled " + (cancelled ? "true" : "false")
			  + " / built " + std::to_string(handle.Built()) + " / total " + std::to_string(handle.Total()));

		ResetSpawnTestWorld();
		LevelRegistry::Get().Unregister(key);
	}


	/** T8 (e): Register → Unregister → IsRegistered が false(Load は Debug で assert するので呼ばない) */
	void RunUnregisterTest(TestResults& results)
	{
		const std::string key = "<t8-e>";
		const bool registered = RegisterSpawnTestLevel(key, 1, 0);
		LevelRegistry::Get().Unregister(key);
		const bool afterUnregister = LevelRegistry::Get().IsRegistered(key);
		// 無いキーの Unregister は何もしない(落ちない)
		LevelRegistry::Get().Unregister("<t8-e-not-registered>");

		const bool passed = registered && !afterUnregister;
		Report(results, "T8 (e) Unregister", passed, passed ? std::string()
			: std::string("登録 ") + (registered ? "true" : "false") + " / 外した後 " + (afterUnregister ? "true" : "false"));
	}


#ifdef AQ_DEBUG_IMGUI
	/** T8 (f): プレビューの置き換えを 1 フレームに 10 回要求し、10 フレーム続けても、エンティティ数が変わらず登録が 1 つだけ */
	void RunPreviewReplaceTest(TestResults& results)
	{
		const std::string name = "T8 (f) プレビューの置き換え";

		aq::level::LevelEditModel model;
		if (!model.FromJson(MakeSpawnTestLevelJson("T8_Preview", 3, 0))) {
			Report(results, name, false, "編集モデルへ読み込めない");
			return;
		}

		aq::ecs::EntityContext&  ctx = aq::ecs::EntityContext::Get();
		std::vector<uint32_t>    counts;
		std::vector<std::string> keys;
		for (int frame = 0; frame < T8_PREVIEW_FRAMES; ++frame) {
			for (int i = 0; i < T8_PREVIEW_REQUESTS; ++i) {
				model.RequestPreview();
			}
			model.ProcessPreviewRequest();
			ctx.FlushPendingCommands();   // 次フレームの手順 3(5.3 節)の Flush の代わり
			counts.push_back(CountEntities());
			keys.push_back(model.GetPreviewKey());
		}

		// 要求が無いフレームでは何もしない
		const std::string lastKey = model.GetPreviewKey();
		model.ProcessPreviewRequest();
		const bool idleKept = model.GetPreviewKey() == lastKey;

		bool sameCount = true;
		for (const uint32_t count : counts) {
			if (count != counts.front()) sameCount = false;
		}
		uint32_t registeredCount = 0;
		for (const std::string& key : keys) {
			if (LevelRegistry::Get().IsRegistered(key)) ++registeredCount;
		}
		std::vector<std::string> uniqueKeys = keys;
		std::sort(uniqueKeys.begin(), uniqueKeys.end());
		uniqueKeys.erase(std::unique(uniqueKeys.begin(), uniqueKeys.end()), uniqueKeys.end());

		const bool spawned = LevelManager::Get().IsSpawned(model.GetPreviewLevelId());
		const bool passed  = counts.front() == 3 && sameCount && registeredCount == 1
			&& uniqueKeys.size() == static_cast<size_t>(T8_PREVIEW_FRAMES) && idleKept && spawned
			&& CountOrphanEntities() == 0;

		std::string countText;
		for (const uint32_t count : counts) {
			countText += (countText.empty() ? "" : ",") + std::to_string(count);
		}
		Report(results, name, passed, passed ? std::string()
			: "エンティティ数 [" + countText + "] / 期待 3 / 登録 " + std::to_string(registeredCount)
			  + " / 置き換え " + std::to_string(uniqueKeys.size()) + " 回 / IsSpawned " + (spawned ? "true" : "false")
			  + " / 要求なしで変わらない " + (idleKept ? "true" : "false"));

		// 後始末(プレビューの Level と登録を外す)
		LevelManager::Get().Unload(model.GetPreviewLevelId());
		ctx.FlushPendingCommands();
		LevelRegistry::Get().Unregister(model.GetPreviewKey());
		ResetSpawnTestWorld();
	}


	/**
	 * T11 (g): 値を変えた Level を一時ファイルへ SaveFile し、LevelSerializer で読んで Load → Flush すると、
	 * エンティティが作られ、変えた値が実体のコンポーネント(serialize)に出る
	 */
	void RunValueSaveLoadTest(TestResults& results)
	{
		namespace fs = std::filesystem;

		const std::string name = "T11 (g) 保存した Level の生成";
		const std::string key  = "<t11-g>";

		// 参照ノードは、保存先が一時ディレクトリでも指す先が変わらないよう、TestData の Prefab を絶対パスで指す
		std::error_code ec;
		const std::string levelPath  = (fs::temp_directory_path(ec) / "ReflectionTest_T11_Value.level.json").generic_string();
		const std::string prefabPath = (fs::absolute(fs::path(TEST_DATA_DIR), ec) / "T6_Base.prefab.json").generic_string();

		JsonValue plainComponents = JsonValue::MakeObject();
		plainComponents.Set("Transform", JsonValue::MakeObject());
		JsonValue plain = JsonValue::MakeObject();
		plain.Set("name", JsonValue(std::string("Plain")));
		plain.Set("components", std::move(plainComponents));
		JsonValue ref = JsonValue::MakeObject();
		ref.Set("name", JsonValue(std::string("Ref")));
		ref.Set("prefab", JsonValue(prefabPath));
		JsonValue entities = JsonValue::MakeArray();
		entities.PushBack(std::move(plain));
		entities.PushBack(std::move(ref));
		JsonValue levelJson = JsonValue::MakeObject();
		levelJson.Set("name", JsonValue(std::string("T11_G")));
		levelJson.Set("entities", std::move(entities));

		aq::level::LevelEditModel model;
		if (!model.FromJson(levelJson)) { Report(results, name, false, "編集モデルへ読み込めない"); return; }

		// 実体ノードの Vector3 と、参照ノードの override の無いコンポーネントの値を変える
		const bool edited =
			model.SetComponentField(IdOf(model, "Plain"), "Transform", "position", aq::util::JsonParser::ParseString("[4,5,6]"))
			&& model.SetComponentField(IdOf(model, "Ref"), "Spawner", "maxCount", JsonValue(7.0));
		if (!edited) { Report(results, name, false, "値を変えられない"); return; }

		if (!model.SaveFile(levelPath)) { Report(results, name, false, "一時ファイルへ保存できない: " + levelPath); return; }

		// 保存した参照ノードには、変えたキーだけが書かれる
		const JsonValue saved = aq::util::JsonParser::ParseFile(levelPath.c_str());
		const JsonValue expectedOverrides = aq::util::JsonParser::ParseString(R"({"components":{"Spawner":{"maxCount":7}}})");
		ReportNodeEquals(results, name + " 保存した差分", OverridesOf(saved["entities"][1]), expectedOverrides);

		// LevelSerializer で読んで生成する
		std::shared_ptr<const aq::level::LevelData> data = aq::level::LevelSerializer::Load(levelPath.c_str());
		if (!data) {
			Report(results, name, false, "保存した Level を LevelSerializer で読めない");
			fs::remove(fs::path(levelPath), ec);
			return;
		}
		LevelRegistry::Get().Register(key, data);

		LevelManager&           levelManager = LevelManager::Get();
		aq::ecs::EntityContext& ctx          = aq::ecs::EntityContext::Get();
		const LevelId           levelId      = levelManager.Load(key);
		ctx.FlushPendingCommands();
		const bool spawned = levelId.IsValid() && levelManager.IsSpawned(levelId);

		std::vector<aq::ecs::EntityHandle> handles;
		aq::ecs::Foreach<aq::ecs::TransformComponent>([&handles](const aq::ecs::Entity& entity, aq::ecs::TransformComponent*)
			{
				handles.push_back(entity.GetHandle());
			});

		const ComponentRegistry& registry      = ComponentRegistry::Get();
		const ComponentMeta*     transformMeta = registry.Find("Transform");
		const ComponentMeta*     spawnerMeta   = registry.Find("Spawner");
		bool positionFound = false;
		bool maxCountFound = false;
		for (const aq::ecs::EntityHandle& handle : handles) {
			if (transformMeta && transformMeta->serialize) {
				JsonValue transform;
				transformMeta->serialize(handle, transform);
				const JsonValue& position = transform["position"];
				if (position.Size() == 3 && position[0].AsDouble() == 4.0 && position[1].AsDouble() == 5.0 && position[2].AsDouble() == 6.0) {
					positionFound = true;
				}
			}
			if (spawnerMeta && spawnerMeta->has && spawnerMeta->serialize && spawnerMeta->has(handle)) {
				JsonValue spawner;
				spawnerMeta->serialize(handle, spawner);
				if (spawner["maxCount"].AsDouble() == 7.0) { maxCountFound = true; }
			}
		}

		const bool passed = spawned && handles.size() >= 2 && positionFound && maxCountFound;
		Report(results, name, passed, passed ? std::string()
			: std::string("IsSpawned ") + (spawned ? "true" : "false") + " / エンティティ数 " + std::to_string(handles.size())
			  + " / Transform.position " + (positionFound ? "あり" : "なし") + " / Spawner.maxCount 7 " + (maxCountFound ? "あり" : "なし"));

		// 後始末(Level と登録と一時ファイルを外す)
		ResetSpawnTestWorld();
		LevelRegistry::Get().Unregister(key);
		fs::remove(fs::path(levelPath), ec);
	}
#endif


	/**
	 * T8 生成と取り消し(7.8 節「9.」)
	 *
	 * 画面無しで Engine と EntityContext を作って行う。
	 * - Engine は Create だけで Initialize しない(ウィンドウ・デバイス・ThreadPool・AppHost を作らない)。
	 *   AppHost が無いので Engine::WaitForRenderIdle は何もしない(プレビューの置き換えが呼ぶ)。
	 * - EntityContext は System を登録せず Update も呼ばない。遅延生成は FlushPendingCommands で、
	 *   非同期ロードは LevelManager::Tick で進める(どちらも本来は System の反復の外で呼ぶもの)。
	 * - new / delete は MemoryManager を初期化しないので既定の HeapAllocator に落ちる(T1〜T7 と同じ)。
	 * - 後始末は 全 Level のアンロード → Tick → Flush → LevelRegistry::Clear → EntityContext::Finalize → Engine::Release の順。
	 */
	void RunSpawnTests(TestResults& results)
	{
		const bool engineCreatedHere = !aq::Engine::IsCreated();
		if (engineCreatedHere) aq::Engine::Create();
		aq::ecs::EntityContext::Initialize();

		RunSpawnedTest(results);
		RunUnloadBeforeFlushTest(results);
		RunCancelRootAsyncTest(results);
		RunCancelChildAsyncTest(results);
		RunUnregisterTest(results);
#ifdef AQ_DEBUG_IMGUI
		RunPreviewReplaceTest(results);
		RunValueSaveLoadTest(results);
#else
		std::printf("        T8 (f) / T11 (g): AQ_DEBUG_IMGUI が無い構成(Release)なので行わない(LevelEditModel が無い)\n");
#endif

		// 後始末
		ResetSpawnTestWorld();
		LevelRegistry::Get().Clear();
		aq::ecs::EntityContext::Finalize();
		if (engineCreatedHere) aq::Engine::Release();
	}


	/**
	 * T9 の試験用 System。Update が呼ばれた回数を数える。
	 * Id で型を分け、Mask が動くモードを宣言する(AddSystem は型で照合するので、別々の System になる)。
	 */
	template <int Id, aq::RunModeMask Mask>
	class RunModeCountSystem : public aq::ecs::SystemBase
	{
	public:
		void Update() override { ++callCount_; }
		aq::RunModeMask GetRunModes() const override { return Mask; }

		static std::atomic<int> callCount_;
	};

	template <int Id, aq::RunModeMask Mask>
	std::atomic<int> RunModeCountSystem<Id, Mask>::callCount_{ 0 };

	/** 宣言なし(既定 = Play のみ) / All / Edit | Play */
	using DefaultModeSystem  = RunModeCountSystem<0, aq::RunModeMask::Play>;
	using AllModeSystem      = RunModeCountSystem<1, aq::RunModeMask::All>;
	using EditPlayModeSystem = RunModeCountSystem<2, aq::RunModeMask::Edit | aq::RunModeMask::Play>;


	/** 既定を使う System(GetRunModes を上書きしない) */
	class UndeclaredModeSystem : public aq::ecs::SystemBase
	{
	public:
		void Update() override { ++callCount_; }

		static std::atomic<int> callCount_;
	};

	std::atomic<int> UndeclaredModeSystem::callCount_{ 0 };


	/** mode の名前 */
	const char* RunModeName(const aq::RunMode mode)
	{
		switch (mode) {
		case aq::RunMode::Edit:  return "Edit";
		case aq::RunMode::Play:  return "Play";
		case aq::RunMode::Pause: return "Pause";
		}
		return "?";
	}


	/**
	 * T9 実行モード(System の選択と、全モードでの Flush)
	 *
	 * T8 と同じく画面無しで Engine(Create のみ)と EntityContext を作る。T8 は System を登録しないので、
	 * T8 の後始末の後に EntityContext を作り直し、System を登録して FinalizeRegistration する。
	 * System は ThreadPool へ出されるので、ここだけ ThreadPool を作る。
	 * - 既定の System(GetRunModes を上書きしない)は Play のときだけ、All はすべて、Edit | Play は Pause 以外で呼ばれる。
	 * - EntityContext::Update(mode) の後の Flush は、どのモードでも行われる(積んだ生成が Update の後に済んでいる)。
	 */
	void RunRunModeTests(TestResults& results)
	{
		const bool engineCreatedHere = !aq::Engine::IsCreated();
		if (engineCreatedHere) aq::Engine::Create();
		aq::util::ThreadPool::Initialize(2);
		aq::ecs::EntityContext::Initialize();

		aq::ecs::EntityContext& ctx = aq::ecs::EntityContext::Get();
		ctx.AddSystem<UndeclaredModeSystem>();
		ctx.AddSystem<DefaultModeSystem>();
		ctx.AddSystem<AllModeSystem>();
		ctx.AddSystem<EditPlayModeSystem>();
		if (!ctx.FinalizeRegistration()) {
			Report(results, "T9 System の登録", false, "FinalizeRegistration に失敗");
		} else {
			struct Expectation
			{
				aq::RunMode mode;
				int         undeclared;
				int         playOnly;
				int         all;
				int         editPlay;
			};
			// 各モードで 1 回 Update したときに、System ごとに 1 回(動く)か 0 回(動かない)
			const Expectation expectations[] = {
				{ aq::RunMode::Edit,  0, 0, 1, 1 },
				{ aq::RunMode::Play,  1, 1, 1, 1 },
				{ aq::RunMode::Pause, 0, 0, 1, 0 },
			};

			for (const Expectation& expectation : expectations) {
				UndeclaredModeSystem::callCount_ = 0;
				DefaultModeSystem::callCount_    = 0;
				AllModeSystem::callCount_        = 0;
				EditPlayModeSystem::callCount_   = 0;

				const uint32_t before = CountEntities();
				ctx.RequestCreateEntity<>();
				const uint32_t queued = CountEntities();
				ctx.Update(expectation.mode);
				const uint32_t after = CountEntities();

				const std::string modeName = RunModeName(expectation.mode);
				const int undeclared = UndeclaredModeSystem::callCount_;
				const int playOnly   = DefaultModeSystem::callCount_;
				const int all        = AllModeSystem::callCount_;
				const int editPlay   = EditPlayModeSystem::callCount_;

				const bool systemsPassed = undeclared == expectation.undeclared && playOnly == expectation.playOnly
					&& all == expectation.all && editPlay == expectation.editPlay;
				Report(results, "T9 " + modeName + " の System", systemsPassed, systemsPassed ? std::string()
					: "未宣言 " + std::to_string(undeclared) + "(期待 " + std::to_string(expectation.undeclared) + ")"
					  + " / Play 宣言 " + std::to_string(playOnly) + "(期待 " + std::to_string(expectation.playOnly) + ")"
					  + " / All " + std::to_string(all) + "(期待 " + std::to_string(expectation.all) + ")"
					  + " / Edit|Play " + std::to_string(editPlay) + "(期待 " + std::to_string(expectation.editPlay) + ")");

				const bool flushPassed = queued == before && after == before + 1;
				Report(results, "T9 " + modeName + " の Flush", flushPassed, flushPassed ? std::string()
					: CountDetail("積んだ直後", queued, before) + " / " + CountDetail("Update 後", after, before + 1));
			}
		}

		// 後始末(System の登録は確定後に外せないので EntityContext ごと作り直す)
		aq::ecs::EntityContext::Finalize();
		aq::util::ThreadPool::Finalize();
		if (engineCreatedHere) aq::Engine::Release();
	}


#ifdef AQ_DEBUG_IMGUI
	using aq::ecs::FieldAttr;
	using aq::ecs::FieldEditEvent;
	using aq::ecs::FieldEditPhase;
	using aq::ecs::FieldItemRect;
	using aq::ecs::ImGuiEditEventVisitor;
	using aq::ecs::ImGuiFieldVisitor;

	/** 画面無しの ImGui の画面の大きさ */
	static constexpr float DISPLAY_WIDTH     = 640.0f;
	static constexpr float DISPLAY_HEIGHT    = 480.0f;
	/** 項目の左端からクリックする位置までの距離(ドラッグの部品・チェックボックスの箱の中に入る) */
	static constexpr float CLICK_OFFSET_X    = 8.0f;
	/** 試験の区切りで空けるフレーム数(1/60 秒 × 30 = 0.5 秒。ダブルクリックの間隔 0.3 秒より長い) */
	static constexpr int   RESET_IDLE_FRAMES = 30;


	/**
	 * T4 / T5 の試験用の型(float、片側だけ範囲付きの float、bool、Vector3、Quaternion、パス、文字列、readOnly、hidden)
	 */
	struct EditTestTarget
	{
		float                value   = 1.0f;
		float                clamped = 1.0f;
		bool                 flag    = false;
		aq::math::Vector3    vec     = aq::math::Vector3(1.0f, 2.0f, 3.0f);
		aq::math::Quaternion rot     = aq::math::Quaternion::Identity;
		std::string          path    = "a.tkm";
		std::string          text    = "hello";
		float                locked  = 5.0f;
		float                secret  = 7.0f;

		/** T4 (7): Vector3 を描く直前に「このフレームで既に別の項目が変わった」状態にする */
		bool                 markEditedBeforeVec = false;
		/** FieldPath が true を返した回数 */
		int                  pathCommitCount     = 0;

		template <typename V>
		void Reflect(V& visitor)
		{
			visitor.Field("value",   value,   "Value");
			visitor.Field("clamped", clamped, "Clamped", FieldAttr{}.Min(0.5f));
			visitor.Field("flag",    flag,    "Flag");
			if (markEditedBeforeVec) ImGui::GetCurrentContext()->AnyIdHasBeenEditedThisFrame = true;
			visitor.Field("vec",     vec,     "Vec");
			visitor.Field("rot",     rot,     "Rot");
			if (visitor.FieldPath("path", path, "Path", FieldAttr{}.Asset(aq::ecs::AssetKind::Model))) ++pathCommitCount;
			visitor.Field("text",    text,    "Text");
			visitor.Field("locked",  locked,  "Locked", FieldAttr{}.ReadOnly());
			visitor.Field("secret",  secret,  "Secret", FieldAttr{}.Hidden());
		}
	};


	/**
	 * 記録した編集イベント(フレーム番号付き)
	 */
	struct LoggedEvent
	{
		int            frame = 0;
		FieldEditEvent event;
	};


	const char* PhaseName(const FieldEditPhase phase)
	{
		switch (phase) {
		case FieldEditPhase::Begin:  return "Begin";
		case FieldEditPhase::Update: return "Update";
		case FieldEditPhase::Commit: return "Commit";
		case FieldEditPhase::Cancel: return "Cancel";
		}
		return "?";
	}


	/** イベント列を 1 行ずつ「f<フレーム> <段階> <キー> <値>」で出す */
	void PrintEvents(const char* title, const std::vector<LoggedEvent>& log)
	{
		std::printf("        %s: %zu 件\n", title, log.size());
		for (const LoggedEvent& logged : log) {
			const std::string value = logged.event.value.IsNull() ? std::string() : " " + StringifyOneLine(logged.event.value);
			std::printf("          f%d %s %s%s\n", logged.frame, PhaseName(logged.event.phase), logged.event.key.c_str(), value.c_str());
		}
	}


	/** キーごとに、Begin の後に Commit か Cancel が必ず 1 つ来るか(Begin の無い Update / Commit / Cancel も不可) */
	bool IsWellFormed(const std::vector<LoggedEvent>& log, std::string& why)
	{
		std::map<std::string, bool> open;
		for (const LoggedEvent& logged : log) {
			bool& isOpen = open[logged.event.key];
			const FieldEditPhase phase = logged.event.phase;
			if (phase == FieldEditPhase::Begin) {
				if (isOpen) { why = "閉じていない Begin の後に Begin: " + logged.event.key; return false; }
				isOpen = true;
			} else if (!isOpen) {
				why = std::string("Begin の無い ") + PhaseName(phase) + ": " + logged.event.key;
				return false;
			} else if (phase == FieldEditPhase::Commit || phase == FieldEditPhase::Cancel) {
				isOpen = false;
			}
		}
		for (const auto& [key, isOpen] : open) {
			if (isOpen) { why = "Commit / Cancel の来ない Begin: " + key; return false; }
		}
		return true;
	}


	size_t CountPhase(const std::vector<LoggedEvent>& log, const FieldEditPhase phase)
	{
		return static_cast<size_t>(std::count_if(log.begin(), log.end(), [phase](const LoggedEvent& logged)
			{
				return logged.event.phase == phase;
			}));
	}


	/** 段階の並び(Update は連続を 1 つに詰める)を "Begin Update Commit" のような文字列にする */
	std::string PhaseSequence(const std::vector<LoggedEvent>& log)
	{
		std::string out;
		FieldEditPhase previous = FieldEditPhase::Cancel;
		bool           hasPrevious = false;
		for (const LoggedEvent& logged : log) {
			const FieldEditPhase phase = logged.event.phase;
			if (hasPrevious && phase == FieldEditPhase::Update && previous == FieldEditPhase::Update) continue;
			out += (out.empty() ? "" : " ") + std::string(PhaseName(phase));
			previous    = phase;
			hasPrevious = true;
		}
		return out;
	}


	/**
	 * 画面を持たない ImGui のコンテキストで、入力を合成して試験用の型を描く
	 *
	 * 入力は 1 種類ずつ 1 フレームに入れる(ImGui の入力キューはフレームをまたいで細切れにするため、
	 * 同じフレームに押下と移動を混ぜない)。
	 */
	class HeadlessImGui
	{
	public:
		enum class VisitorKind : uint8_t { EditEvent, Field };

	private:
		ImGuiContext*              context_     = nullptr;
		int                        frame_       = 0;
		ImVec2                     mouse_       = ImVec2(-FLT_MAX, -FLT_MAX);


	public:
		EditTestTarget             target;
		VisitorKind                visitorKind  = VisitorKind::EditEvent;
		/** false の間は試験用の型を描かない(ウィンドウは描く) */
		bool                       drawFields   = true;
		std::vector<LoggedEvent>   log;
		std::vector<FieldItemRect> itemRects;


	public:
		HeadlessImGui()
		{
			context_ = ImGui::CreateContext();
			ImGui::SetCurrentContext(context_);
			ImGuiIO& io = ImGui::GetIO();
			io.DisplaySize           = ImVec2(DISPLAY_WIDTH, DISPLAY_HEIGHT);
			io.DeltaTime             = 1.0f / 60.0f;
			io.IniFilename           = nullptr;
			io.LogFilename           = nullptr;
			// Ctrl を文字どおり Ctrl として扱う(Mac の既定の Cmd との入れ替えをしない)
			io.ConfigMacOSXBehaviors = false;

			// レンダラーが無いので、フォントアトラスを旧来の経路で自分で作る
			// (RendererHasTextures を立てないバックエンドは NewFrame の前にアトラスを作っておく必要がある)
			unsigned char* pixels = nullptr;
			int            width  = 0;
			int            height = 0;
			io.Fonts->GetTexDataAsAlpha8(&pixels, &width, &height);
		}

		~HeadlessImGui()
		{
			ImGui::DestroyContext(context_);
		}

		HeadlessImGui(const HeadlessImGui&)            = delete;
		HeadlessImGui& operator=(const HeadlessImGui&) = delete;


	public:
		/** 1 フレーム進める(入力は呼ぶ前にキューへ入れておく) */
		void Frame()
		{
			++frame_;
			ImGui::NewFrame();
			ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
			ImGui::SetNextWindowSize(ImVec2(DISPLAY_WIDTH, DISPLAY_HEIGHT));
			ImGui::Begin("ReflectionTest", nullptr,
				ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
			if (drawFields) {
				if (visitorKind == VisitorKind::EditEvent) {
					ImGuiEditEventVisitor visitor;
					visitor.recordItemRects = true;
					target.Reflect(visitor);
					for (FieldEditEvent& event : visitor.events) {
						log.push_back(LoggedEvent{ frame_, std::move(event) });
					}
					itemRects = std::move(visitor.itemRects);
				} else {
					ImGuiFieldVisitor visitor;
					target.Reflect(visitor);
				}
			}
			ImGui::End();
			ImGui::Render();
		}

		void Idle(const int count)
		{
			for (int i = 0; i < count; ++i) Frame();
		}

		void MoveTo(const float x, const float y)
		{
			mouse_ = ImVec2(x, y);
			ImGui::GetIO().AddMousePosEvent(x, y);
			Frame();
		}

		/** 1 フレームに dx ずつ count 回動かす */
		void MoveBy(const float dx, const int count)
		{
			for (int i = 0; i < count; ++i) MoveTo(mouse_.x + dx, mouse_.y);
		}

		void Button(const bool down)
		{
			ImGui::GetIO().AddMouseButtonEvent(0, down);
			Frame();
		}

		void Key(const ImGuiKey key, const bool down)
		{
			ImGui::GetIO().AddKeyEvent(key, down);
			Frame();
		}

		void Ctrl(const bool down)
		{
			ImGuiIO& io = ImGui::GetIO();
			io.AddKeyEvent(ImGuiKey_LeftCtrl, down);
			io.AddKeyEvent(ImGuiMod_Ctrl, down);
			Frame();
		}

		void TapKey(const ImGuiKey key)
		{
			Key(key, true);
			Key(key, false);
		}

		void Type(const char* text)
		{
			for (const char* c = text; *c; ++c) {
				ImGui::GetIO().AddInputCharacter(static_cast<unsigned int>(*c));
			}
			Frame();
		}

		/** 項目の矩形(直前に描いたフレームのもの)。無ければ false */
		bool FindRect(const char* key, FieldItemRect& out) const
		{
			for (const FieldItemRect& rect : itemRects) {
				if (rect.key == key) {
					out = rect;
					return true;
				}
			}
			return false;
		}

		/** 項目の左端寄り(1 つ目の部品・チェックボックスの箱)へマウスを動かす */
		bool MoveToItem(const char* key)
		{
			FieldItemRect rect;
			if (!FindRect(key, rect)) return false;
			MoveTo(rect.min.x + CLICK_OFFSET_X, (rect.min.y + rect.max.y) * 0.5f);
			return true;
		}

		/** 項目をクリックする(押して離す) */
		bool Click(const char* key)
		{
			if (!MoveToItem(key)) return false;
			Button(true);
			Button(false);
			return true;
		}

		/** 項目をドラッグする(押して dx ずつ count フレーム動かして離す) */
		bool Drag(const char* key, const float dx, const int count)
		{
			if (!MoveToItem(key)) return false;
			Button(true);
			MoveBy(dx, count);
			Button(false);
			return true;
		}

		/** Ctrl+クリックで直接入力にし、文字を打つ(確定はしない) */
		bool CtrlClickAndType(const char* key, const char* text)
		{
			if (!MoveToItem(key)) return false;
			Ctrl(true);
			Button(true);
			Button(false);
			Ctrl(false);   // Ctrl を押したままだと文字入力が無視される
			Type(text);
			return true;
		}

		/** 文字列の項目をクリックし、中身を消して text を打つ(確定はしない) */
		bool ReplaceText(const char* key, const char* text, const size_t currentLength)
		{
			if (!Click(key)) return false;
			TapKey(ImGuiKey_End);
			for (size_t i = 0; i < currentLength; ++i) TapKey(ImGuiKey_Backspace);
			Type(text);
			return true;
		}

		/** 試験の区切り: 入力を離し、マウスを外へ出し、記録を消す */
		void Reset()
		{
			ImGuiIO& io = ImGui::GetIO();
			io.AddMouseButtonEvent(0, false);
			Frame();
			io.AddKeyEvent(ImGuiKey_LeftCtrl, false);
			io.AddKeyEvent(ImGuiMod_Ctrl, false);
			Frame();
			MoveTo(DISPLAY_WIDTH - 4.0f, DISPLAY_HEIGHT - 4.0f);
			drawFields                 = true;
			visitorKind                = VisitorKind::EditEvent;
			target.markEditedBeforeVec = false;
			// 前の試験のクリックと同じ位置を続けてクリックするとダブルクリック(= 直接入力)になるので、
			// ダブルクリックの間隔(io.MouseDoubleClickTime)より長く空ける
			Idle(RESET_IDLE_FRAMES);
			log.clear();
		}
	};


	/** (1)〜(7) の共通の確かめ: 形が整っていること */
	bool CheckWellFormed(const std::vector<LoggedEvent>& log, std::string& detail)
	{
		std::string why;
		if (IsWellFormed(log, why)) return true;
		detail = why;
		return false;
	}


	/** T4 編集イベント */
	void RunEditEventTests(TestResults& results, HeadlessImGui& gui)
	{
		// 項目の矩形を取る
		gui.Reset();

		// (1) float のドラッグ
		{
			gui.Reset();
			std::string detail;
			bool passed = gui.Drag("value", 10.0f, 3);
			const std::vector<LoggedEvent> events = gui.log;
			PrintEvents("T4 (1) float のドラッグ", events);
			passed = passed && CheckWellFormed(events, detail);
			if (passed) {
				passed = events.size() >= 3
					&& events.front().event.phase == FieldEditPhase::Begin
					&& events.back().event.phase == FieldEditPhase::Commit
					&& CountPhase(events, FieldEditPhase::Begin) == 1
					&& CountPhase(events, FieldEditPhase::Update) >= 1
					&& CountPhase(events, FieldEditPhase::Commit) == 1
					&& CountPhase(events, FieldEditPhase::Cancel) == 0
					&& events.front().event.value.AsFloat() == 1.0f
					&& events.back().event.value.AsFloat() == gui.target.value
					&& gui.target.value != 1.0f;
				if (!passed) detail = "列: " + PhaseSequence(events);
			}
			Report(results, "T4 (1) float のドラッグ", passed, detail);
		}

		// (2) 押して動かさずに離す
		{
			gui.Reset();
			std::string detail;
			bool passed = gui.Click("value");
			const std::vector<LoggedEvent> events = gui.log;
			PrintEvents("T4 (2) 押して動かさずに離す", events);
			passed = passed && CheckWellFormed(events, detail);
			if (passed) {
				passed = PhaseSequence(events) == "Begin Cancel";
				if (!passed) detail = "列: " + PhaseSequence(events);
			}
			Report(results, "T4 (2) 押して動かさずに離す", passed, detail);
		}

		// (3) チェックボックスのクリック
		{
			gui.Reset();
			std::string detail;
			const bool before = gui.target.flag;
			bool passed = gui.Click("flag");
			const std::vector<LoggedEvent> events = gui.log;
			PrintEvents("T4 (3) チェックボックス", events);
			passed = passed && CheckWellFormed(events, detail);
			if (passed) {
				passed = PhaseSequence(events) == "Begin Update Commit"
					&& gui.target.flag != before
					&& events.back().event.value.AsBool() == gui.target.flag;
				if (!passed) detail = "列: " + PhaseSequence(events);
			}
			Report(results, "T4 (3) チェックボックス", passed, detail);
		}

		// (4) Vector3 の 1 成分のドラッグ
		{
			gui.Reset();
			std::string detail;
			bool passed = gui.Drag("vec", 10.0f, 3);
			const std::vector<LoggedEvent> events = gui.log;
			PrintEvents("T4 (4) Vector3 の 1 成分のドラッグ", events);
			passed = passed && CheckWellFormed(events, detail);
			if (passed) {
				passed = PhaseSequence(events) == "Begin Update Commit"
					&& gui.target.vec.x != 1.0f
					&& gui.target.vec.y == 2.0f
					&& gui.target.vec.z == 3.0f;
				if (!passed) detail = "列: " + PhaseSequence(events);
			}
			Report(results, "T4 (4) Vector3 の 1 成分のドラッグ", passed, detail);
		}

		// (5) パスと文字列: 値を変えて Enter で Begin と Commit が同じフレームに 1 組、同じ値の Enter では何も出ない
		{
			struct TextCase { const char* key; const char* newText; std::string* value; };
			const TextCase cases[] = {
				{ "path", "b.tkm", &gui.target.path },
				{ "text", "world", &gui.target.text },
			};
			for (const TextCase& textCase : cases) {
				const std::string name = std::string("T4 (5) ") + textCase.key;

				// 値を変えて Enter
				gui.Reset();
				const std::string before     = *textCase.value;
				const int         pathBefore = gui.target.pathCommitCount;
				bool passed = gui.ReplaceText(textCase.key, textCase.newText, before.size());
				gui.TapKey(ImGuiKey_Enter);
				const std::vector<LoggedEvent> changed = gui.log;
				PrintEvents((name + " 値を変えて Enter").c_str(), changed);
				std::string detail;
				passed = passed && CheckWellFormed(changed, detail);
				if (passed) {
					passed = changed.size() == 2
						&& changed[0].event.phase == FieldEditPhase::Begin
						&& changed[1].event.phase == FieldEditPhase::Commit
						&& changed[0].frame == changed[1].frame
						&& changed[0].event.value.AsString() == before
						&& changed[1].event.value.AsString() == textCase.newText
						&& *textCase.value == textCase.newText;
					if (!passed) detail = "列: " + PhaseSequence(changed);
				}

				// 同じ値で Enter
				gui.Reset();
				const int pathAfterChange = gui.target.pathCommitCount;
				passed = gui.Click(textCase.key) && passed;
				gui.TapKey(ImGuiKey_Enter);
				const std::vector<LoggedEvent> same = gui.log;
				PrintEvents((name + " 同じ値で Enter").c_str(), same);
				if (passed && !same.empty()) {
					passed = false;
					detail = "同じ値の Enter でイベントが出た: " + PhaseSequence(same);
				}

				// FieldPath の戻り値は「確定し、かつ値が変わった」ときだけ true
				if (passed && std::string_view(textCase.key) == "path") {
					passed = (pathAfterChange == pathBefore + 1) && (gui.target.pathCommitCount == pathAfterChange);
					if (!passed) detail = "FieldPath の戻り値が true になった回数が違う";
				}
				Report(results, name, passed, detail);
			}
		}

		// (6) readOnly と hidden
		{
			gui.Reset();
			std::string detail;
			const float lockedBefore = gui.target.locked;
			bool passed = gui.Drag("locked", 10.0f, 3);
			gui.Click("locked");
			const std::vector<LoggedEvent> events = gui.log;
			PrintEvents("T4 (6) readOnly のドラッグとクリック", events);
			FieldItemRect hiddenRect;
			const bool hasHiddenRect = gui.FindRect("secret", hiddenRect);
			passed = passed && events.empty() && gui.target.locked == lockedBefore && !hasHiddenRect;
			if (!passed) {
				detail = hasHiddenRect ? "hidden が itemRects に出た" : "readOnly でイベントが出たか値が変わった";
			}
			Report(results, "T4 (6) readOnly と hidden", passed, detail);
		}

		// (7) 同じフレームで先に別の項目が変わっていても、Vector3 のドラッグに Update が出る
		{
			gui.Reset();
			gui.target.markEditedBeforeVec = true;
			std::string detail;
			bool passed = gui.Drag("vec", 10.0f, 3);
			const std::vector<LoggedEvent> events = gui.log;
			PrintEvents("T4 (7) 先に別の項目が変わったフレームの Vector3", events);
			passed = passed && CheckWellFormed(events, detail);
			if (passed) {
				passed = PhaseSequence(events) == "Begin Update Commit";
				if (!passed) detail = "列: " + PhaseSequence(events);
			}
			Report(results, "T4 (7) 先に別の項目が変わったフレームの Vector3", passed, detail);
		}

		// (8) ドラッグの途中で描くのをやめ、再び描いても、古い操作の Commit / Cancel が出ない
		{
			gui.Reset();
			bool passed = gui.MoveToItem("value");
			gui.Button(true);
			gui.MoveBy(10.0f, 2);
			const size_t beforeHide = gui.log.size();
			gui.drawFields = false;
			gui.Idle(2);
			gui.drawFields = true;
			gui.MoveBy(10.0f, 2);
			gui.Button(false);
			gui.Idle(2);
			const std::vector<LoggedEvent> events = gui.log;
			PrintEvents("T4 (8) ドラッグの途中で描くのをやめる", events);
			const std::vector<LoggedEvent> afterHide(events.begin() + static_cast<std::ptrdiff_t>(std::min(beforeHide, events.size())), events.end());
			passed = passed
				&& PhaseSequence(std::vector<LoggedEvent>(events.begin(), events.begin() + static_cast<std::ptrdiff_t>(std::min(beforeHide, events.size())))) == "Begin Update"
				&& afterHide.empty();
			Report(results, "T4 (8) ドラッグの途中で描くのをやめる", passed,
				passed ? std::string() : "列: " + PhaseSequence(events));
		}
		{
			gui.Reset();
			bool passed = gui.CtrlClickAndType("value", "3");
			const size_t beforeHide = gui.log.size();
			gui.drawFields = false;
			gui.Idle(2);
			gui.drawFields = true;
			gui.Idle(3);
			const std::vector<LoggedEvent> events = gui.log;
			PrintEvents("T4 (8) 直接入力の途中で描くのをやめる", events);
			const std::vector<LoggedEvent> afterHide(events.begin() + static_cast<std::ptrdiff_t>(std::min(beforeHide, events.size())), events.end());
			// 古い操作の Commit / Cancel が出ず、Begin の無い Update も出ない。出るなら同じフレームの Begin と Commit の 1 組
			bool afterOk = afterHide.empty();
			if (!afterOk && afterHide.size() == 2) {
				afterOk = afterHide[0].event.phase == FieldEditPhase::Begin
					&& afterHide[1].event.phase == FieldEditPhase::Commit
					&& afterHide[0].frame == afterHide[1].frame;
			}
			passed = passed && afterOk;
			Report(results, "T4 (8) 直接入力の途中で描くのをやめる", passed,
				passed ? std::string() : "列: " + PhaseSequence(events));
		}

		// 記録だけ: DragFloat3 で部品を Tab で移ったときの列(合否に使わない。設計 6.4 節 3)
		{
			gui.Reset();
			gui.CtrlClickAndType("vec", "4");
			gui.TapKey(ImGuiKey_Tab);
			gui.Type("5");
			gui.TapKey(ImGuiKey_Enter);
			gui.Idle(2);
			PrintEvents("T4 記録 DragFloat3 の Tab 移動", gui.log);
			std::printf("          vec = (%.3f, %.3f, %.3f)\n", gui.target.vec.x, gui.target.vec.y, gui.target.vec.z);
		}

		gui.Reset();
	}


	/** T5 属性: 片側だけ範囲付きの float は下限に収まり、範囲の無い float は制限されない */
	void RunAttributeTests(TestResults& results, HeadlessImGui& gui)
	{
		// 項目の矩形は編集イベント Visitor で取る(2 つの Visitor は同じ配置で描く)
		gui.Reset();

		struct VisitorCase { HeadlessImGui::VisitorKind kind; const char* name; };
		const VisitorCase visitors[] = {
			{ HeadlessImGui::VisitorKind::Field,     "ImGuiFieldVisitor" },
			{ HeadlessImGui::VisitorKind::EditEvent, "ImGuiEditEventVisitor" },
		};
		for (const VisitorCase& visitorCase : visitors) {
			const std::string prefix = std::string("T5 ") + visitorCase.name + " ";

			// 下限付き: ドラッグで下限の外へ
			{
				gui.Reset();
				gui.visitorKind    = visitorCase.kind;
				gui.target.clamped = 1.0f;
				const bool moved = gui.Drag("clamped", -20.0f, 10);
				const bool passed = moved && gui.target.clamped == 0.5f;
				char detail[64];
				std::snprintf(detail, sizeof(detail), "値 %.3f", gui.target.clamped);
				Report(results, prefix + "下限付き ドラッグ", passed, passed ? std::string() : detail);
			}
			// 下限付き: Ctrl+クリックで下限の外の値を入力
			{
				gui.Reset();
				gui.visitorKind    = visitorCase.kind;
				gui.target.clamped = 1.0f;
				const bool typed = gui.CtrlClickAndType("clamped", "-5");
				gui.TapKey(ImGuiKey_Enter);
				const bool passed = typed && gui.target.clamped == 0.5f;
				char detail[64];
				std::snprintf(detail, sizeof(detail), "値 %.3f", gui.target.clamped);
				Report(results, prefix + "下限付き 直接入力", passed, passed ? std::string() : detail);
			}
			// 範囲なし: ドラッグは制限されない
			{
				gui.Reset();
				gui.visitorKind  = visitorCase.kind;
				gui.target.value = 1.0f;
				const bool moved = gui.Drag("value", -20.0f, 10);
				const bool passed = moved && gui.target.value < 0.0f;
				char detail[64];
				std::snprintf(detail, sizeof(detail), "値 %.3f", gui.target.value);
				Report(results, prefix + "範囲なし ドラッグ", passed, passed ? std::string() : detail);
			}
			// 範囲なし: 直接入力も制限されない
			{
				gui.Reset();
				gui.visitorKind  = visitorCase.kind;
				gui.target.value = 1.0f;
				const bool typed = gui.CtrlClickAndType("value", "-5");
				gui.TapKey(ImGuiKey_Enter);
				const bool passed = typed && gui.target.value == -5.0f;
				char detail[64];
				std::snprintf(detail, sizeof(detail), "値 %.3f", gui.target.value);
				Report(results, prefix + "範囲なし 直接入力", passed, passed ? std::string() : detail);
			}
		}
		gui.Reset();
	}


	/** T4 / T5 を画面無しの ImGui で回す */
	void RunImGuiTests(TestResults& results)
	{
		HeadlessImGui gui;
		RunEditEventTests(results, gui);
		RunAttributeTests(results, gui);
	}
#endif


	/** T14 (a) で受け取った文字列(どのスレッドからも来るのでミューテックスの下で控える) */
	std::mutex               g_logListenerMutex;
	std::vector<std::string> g_logListenerReceived;


	/** T14 (a) で登録する関数 */
	void LogListenerForTest(const char* text)
	{
		std::lock_guard<std::mutex> lock(g_logListenerMutex);
		g_logListenerReceived.push_back(text);
	}


	/** T14 (a) で受け取った中に marker を含むものがあるか(あれば outText にその文字列) */
	bool FindReceivedLog(const std::string& marker, std::string* outText)
	{
		std::lock_guard<std::mutex> lock(g_logListenerMutex);
		for (const std::string& text : g_logListenerReceived) {
			if (text.find(marker) == std::string::npos) continue;
			if (outText != nullptr) {
				*outText = text;
			}
			return true;
		}
		return false;
	}


	/** T14 (a): SetLogListener で登録した関数に StartupLog と EnginePrintf(Debug だけ)が届き、外すと届かない */
	void RunLogListenerTest(TestResults& results)
	{
		const std::string name = "T14 (a)";
		{
			std::lock_guard<std::mutex> lock(g_logListenerMutex);
			g_logListenerReceived.clear();
		}
		aq::debug::SetLogListener(&LogListenerForTest);

		// StartupLog は StartupMark で整形した 1 行("[startup] 経過ms (+差分) 本文")で届く
		aq::StartupLog("T14 startup marker");
		std::string received;
		const bool startupReceived  = FindReceivedLog("T14 startup marker", &received);
		const bool startupFormatted = startupReceived && received.rfind("[startup] ", 0) == 0;
		Report(results, name + " StartupLog が整形した 1 行で届く", startupFormatted,
			startupFormatted ? std::string() : "受け取った [" + received + "]");

		// EnginePrintf は Debug だけ出る(Release では式ごと消える)
		EnginePrintf("T14 printf marker %d\n", 1);
		const bool printfReceived = FindReceivedLog("T14 printf marker 1", nullptr);
#ifdef _DEBUG
		Report(results, name + " EnginePrintf が Debug で届く", printfReceived, printfReceived ? std::string() : "届かない");
#else
		Report(results, name + " EnginePrintf が Release で届かない", !printfReceived, printfReceived ? "届いた" : std::string());
#endif

		aq::debug::SetLogListener(nullptr);
		aq::StartupLog("T14 detached marker");
		const bool detachedReceived = FindReceivedLog("T14 detached marker", nullptr);
		Report(results, name + " nullptr で外すと届かない", !detachedReceived, detachedReceived ? "外した後に届いた" : std::string());
	}


	/** 行の列を 1 行の文字列にする(失敗の詳細表示用) */
	std::string JoinLinesForDetail(const std::vector<std::string>& lines)
	{
		std::string out = "[";
		for (size_t i = 0; i < lines.size(); ++i) {
			if (i > 0) out += ", ";
			out += "\"" + lines[i] + "\"";
		}
		out += "]";
		return out;
	}


	/** 重要度の表示名(失敗の詳細表示用) */
	const char* SeverityName(const editor::LogSeverity severity)
	{
		switch (severity) {
		case editor::LogSeverity::Info:    return "Info";
		case editor::LogSeverity::Warning: return "Warning";
		case editor::LogSeverity::Error:   return "Error";
		}
		return "?";
	}


	/** T14 (b): ConsoleLog の行の分割・重要度の推定・上限・CopySince・Clear・Attach と Detach */
	void RunConsoleLogTest(TestResults& results)
	{
		const std::string name = "T14 (b) ConsoleLog";

		// 改行での分割(\r を落とし、末尾の空行を落とし、途中の空行は残す)
		{
			struct Case
			{
				const char*              label;
				const char*              text;
				std::vector<std::string> expected;
			};
			const Case cases[] = {
				{ "LF",                 "a\nb",       { "a", "b" } },
				{ "CRLF",               "a\r\nb\r\n", { "a", "b" } },
				{ "末尾の空行を落とす", "a\n\n\n",    { "a" } },
				{ "途中の空行は残す",   "a\n\nb",     { "a", "", "b" } },
				{ "改行なし",           "a",          { "a" } },
				{ "空",                 "",           {} },
				{ "改行だけ",           "\r\n",       {} },
			};
			for (const Case& c : cases) {
				std::vector<std::string> actual;
				editor::ConsoleLog::SplitLines(c.text, actual);
				const bool passed = actual == c.expected;
				Report(results, name + " 分割 " + c.label, passed,
					passed ? std::string() : "期待 " + JoinLinesForDetail(c.expected) + " / 実際 " + JoinLinesForDetail(actual));
			}
		}

		// 重要度の推定(英字は小文字にして探す)
		{
			struct Case
			{
				const char*         text;
				editor::LogSeverity expected;
			};
			const Case cases[] = {
				{ "Shader compile ERROR: x",                    editor::LogSeverity::Error },
				{ "[editor] open failed: missing.level.json",   editor::LogSeverity::Error },
				{ "Assertion failed: expr",                     editor::LogSeverity::Error },
				{ "[crash] exception 0xC0000005",               editor::LogSeverity::Error },
				{ "読み込みエラー",                             editor::LogSeverity::Error },
				{ "保存に失敗しました",                         editor::LogSeverity::Error },
				{ "WARNING: low memory",                        editor::LogSeverity::Warning },
				{ "[vk] Warn: x",                               editor::LogSeverity::Warning },
				{ "警告: 何か",                                 editor::LogSeverity::Warning },
				{ "[startup]     12.0 ms  (+    1.0)  WinMain", editor::LogSeverity::Info },
				{ "loaded 3 entities",                          editor::LogSeverity::Info },
				{ "",                                           editor::LogSeverity::Info },
			};
			for (const Case& c : cases) {
				const editor::LogSeverity actual = editor::ConsoleLog::EstimateSeverity(c.text);
				Report(results, name + " 重要度 \"" + c.text + "\"", actual == c.expected,
					actual == c.expected ? std::string() : std::string("期待 ") + SeverityName(c.expected) + " / 実際 " + SeverityName(actual));
			}
		}

		// Append は行ごとに通し番号と重要度を付ける
		{
			editor::ConsoleLog log;
			log.Append("info line\nwarning line\r\nerror line\n\n");
			std::vector<editor::ConsoleLine> lines;
			const uint64_t last = log.CopySince(0, lines);
			const bool passed = lines.size() == 3 && last == 3
				&& lines[0].serial == 1 && lines[0].text == "info line"    && lines[0].severity == editor::LogSeverity::Info
				&& lines[1].serial == 2 && lines[1].text == "warning line" && lines[1].severity == editor::LogSeverity::Warning
				&& lines[2].serial == 3 && lines[2].text == "error line"   && lines[2].severity == editor::LogSeverity::Error;
			Report(results, name + " Append", passed,
				passed ? std::string() : "行数 " + std::to_string(lines.size()) + " / 最後の番号 " + std::to_string(last));
		}

		// 上限を超えたら古いものから消える
		{
			static constexpr size_t OVERFLOW_COUNT = 10;
			editor::ConsoleLog log;
			for (size_t i = 0; i < editor::ConsoleLog::MAX_LINES + OVERFLOW_COUNT; ++i) {
				log.Append(("line " + std::to_string(i)).c_str());
			}
			std::vector<editor::ConsoleLine> lines;
			const uint64_t last = log.CopySince(0, lines);
			bool contiguous = lines.size() == editor::ConsoleLog::MAX_LINES;
			for (size_t i = 0; contiguous && i < lines.size(); ++i) {
				contiguous = lines[i].serial == OVERFLOW_COUNT + 1 + i && lines[i].text == "line " + std::to_string(OVERFLOW_COUNT + i);
			}
			const bool passed = log.GetLineCount() == editor::ConsoleLog::MAX_LINES && contiguous
				&& last == editor::ConsoleLog::MAX_LINES + OVERFLOW_COUNT;
			Report(results, name + " 上限 " + std::to_string(editor::ConsoleLog::MAX_LINES) + " 行", passed,
				passed ? std::string() : "行数 " + std::to_string(lines.size()) + " / 最後の番号 " + std::to_string(last)
					+ (lines.empty() ? std::string() : " / 先頭 [" + lines.front().text + "]"));
		}

		// CopySince は新しい行だけを返し、Clear は通し番号を戻さない
		{
			editor::ConsoleLog log;
			log.Append("a\nb");
			std::vector<editor::ConsoleLine> first;
			const uint64_t afterFirst = log.CopySince(0, first);
			log.Append("c");
			std::vector<editor::ConsoleLine> second;
			const uint64_t afterSecond = log.CopySince(afterFirst, second);
			std::vector<editor::ConsoleLine> none;
			const uint64_t afterNone = log.CopySince(afterSecond, none);
			const bool sincePassed = first.size() == 2 && afterFirst == 2
				&& second.size() == 1 && second[0].text == "c" && second[0].serial == 3 && afterSecond == 3
				&& none.empty() && afterNone == 3;
			Report(results, name + " CopySince が新しい行だけを返す", sincePassed,
				sincePassed ? std::string() : "1 回目 " + std::to_string(first.size()) + " 行 / 2 回目 " + std::to_string(second.size())
					+ " 行 / 3 回目 " + std::to_string(none.size()) + " 行");

			log.Clear();
			std::vector<editor::ConsoleLine> cleared;
			const uint64_t afterClear = log.CopySince(0, cleared);
			log.Append("d");
			std::vector<editor::ConsoleLine> appended;
			log.CopySince(afterSecond, appended);
			const bool clearPassed = cleared.empty() && afterClear == 0 && log.GetLineCount() == 1
				&& appended.size() == 1 && appended[0].text == "d" && appended[0].serial == 4;
			Report(results, name + " Clear", clearPassed,
				clearPassed ? std::string() : "Clear の後に " + std::to_string(cleared.size()) + " 行 / 足した後に " + std::to_string(appended.size()) + " 行");
		}

		// Attach で NotifyLogListener が届き、Detach で届かなくなる
		{
			editor::ConsoleLog log;
			log.Attach();
			aq::debug::NotifyLogListener("attached line\n");
			log.Detach();
			aq::debug::NotifyLogListener("detached line\n");
			std::vector<editor::ConsoleLine> lines;
			log.CopySince(0, lines);
			const bool passed = lines.size() == 1 && lines[0].text == "attached line";
			Report(results, name + " Attach と Detach", passed, passed ? std::string() : "行数 " + std::to_string(lines.size()));
		}
	}


	/** T14 (c): 4 スレッドから同時に 1000 行ずつ送り、行数と各スレッドの順序が保たれる */
	void RunConsoleLogThreadTest(TestResults& results)
	{
		static constexpr int THREAD_COUNT     = 4;
		static constexpr int LINES_PER_THREAD = 1000;
		static_assert(static_cast<size_t>(THREAD_COUNT * LINES_PER_THREAD) <= editor::ConsoleLog::MAX_LINES,
			"上限を超えると古い行が消えて数えられない");

		const std::string  name = "T14 (c) 複数スレッド";
		editor::ConsoleLog log;
		log.Attach();
		{
			std::vector<std::thread> threads;
			for (int t = 0; t < THREAD_COUNT; ++t) {
				threads.emplace_back([t]()
					{
						char text[64];
						for (int i = 0; i < LINES_PER_THREAD; ++i) {
							std::snprintf(text, sizeof(text), "T14c %d %d\n", t, i);
							aq::debug::NotifyLogListener(text);
						}
					});
			}
			for (std::thread& thread : threads) {
				thread.join();
			}
		}
		log.Detach();

		std::vector<editor::ConsoleLine> lines;
		log.CopySince(0, lines);

		// 各スレッドの行が 0 から順に並んでいるか(ほかのログが混ざっても数えない)
		std::array<int, THREAD_COUNT> nextIndex = {};
		size_t testLineCount = 0;
		bool   ordered       = true;
		for (const editor::ConsoleLine& line : lines) {
			int thread = -1;
			int index  = -1;
			if (std::sscanf(line.text.c_str(), "T14c %d %d", &thread, &index) != 2) continue;
			++testLineCount;
			if (thread < 0 || thread >= THREAD_COUNT || index != nextIndex[static_cast<size_t>(thread)]) {
				ordered = false;
				continue;
			}
			++nextIndex[static_cast<size_t>(thread)];
		}
		bool complete = true;
		for (const int count : nextIndex) {
			complete = complete && count == LINES_PER_THREAD;
		}

		const bool passed = testLineCount == static_cast<size_t>(THREAD_COUNT * LINES_PER_THREAD) && ordered && complete;
		Report(results, name, passed,
			passed ? std::string() : "行数 " + std::to_string(testLineCount) + " / 順序 " + (ordered ? "OK" : "NG"));
	}


	/**
	 * T14 ログの通知
	 *
	 * エンジンの SetLogListener と、Editor の ConsoleLog(ConsoleLog.cpp を直接コンパイルする)を試す。
	 * 画面も Engine も作らない。登録した関数は最後に必ず外す(後のログが試験用の関数へ流れないように)
	 */
	void RunLogTests(TestResults& results)
	{
		RunLogListenerTest(results);
		RunConsoleLogTest(results);
		RunConsoleLogThreadTest(results);
		aq::debug::SetLogListener(nullptr);
	}


	/** T15 (a) ClassifyAsset: 拡張子の大文字小文字、二重拡張子、フォルダを含むパス、種類にならないもの */
	void RunAssetClassifyTest(TestResults& results)
	{
		using aq::ecs::AssetKind;

		struct Case
		{
			const char* path;
			AssetKind   expected;
		};
		const Case cases[] = {
			{ "Assets/Character/Character.fbx",    AssetKind::Model },
			{ "Assets/Old/Stage.tkm",              AssetKind::Model },
			{ "Assets/Tex/Wall.DDS",               AssetKind::Texture },
			{ "Assets/Tex/Wall.png",               AssetKind::Texture },
			{ "Assets/Tex/Photo.jpeg",             AssetKind::Texture },
			{ "Assets/Tex/Photo.jpg",              AssetKind::Texture },
			{ "Assets/Tex/Normal.tga",             AssetKind::Texture },
			{ "Assets/Prefabs/Enemy.Prefab.JSON",  AssetKind::Prefab },
			{ "Assets/Levels/Stage.level.json",    AssetKind::Level },
			{ "Assets/Fx/Fire.particle",           AssetKind::Particle },
			{ "Assets/Sound/Hit.wav",              AssetKind::Audio },
			{ "Assets/Sound/Bgm.OGG",              AssetKind::Audio },
			{ "Assets/Data/config.json",           AssetKind::None },
			{ "Assets/Data/README",                AssetKind::None },
			{ "Assets/dir.png/readme",             AssetKind::None },
		};

		for (const Case& c : cases) {
			const AssetKind actual = editor::AssetCatalog::ClassifyAsset(c.path);
			Report(results, std::string("T15 (a) ClassifyAsset ") + c.path, actual == c.expected,
				actual == c.expected ? std::string() : "種類 " + std::to_string(static_cast<int>(actual)));
		}

		struct TagCase
		{
			AssetKind   kind;
			const char* tag;
		};
		const TagCase tagCases[] = {
			{ AssetKind::Model, "[M]" }, { AssetKind::Texture, "[T]" }, { AssetKind::Prefab, "[P]" },
			{ AssetKind::Level, "[L]" }, { AssetKind::Particle, "[FX]" }, { AssetKind::Audio, "[A]" },
			{ AssetKind::None, "" },
		};
		bool tagsPassed = true;
		for (const TagCase& c : tagCases) {
			if (std::string(editor::AssetCatalog::GetKindTag(c.kind)) != c.tag) tagsPassed = false;
		}
		Report(results, "T15 (a) GetKindTag", tagsPassed, std::string());
	}


	/** フォルダの子の名前を ',' でつないだ文字列(試験の比較用) */
	std::string JoinFolderNames(const editor::AssetFolder& folder)
	{
		std::string text;
		for (const editor::AssetFolder& child : folder.folders) {
			if (!text.empty()) text += ",";
			text += child.name;
		}
		return text;
	}


	/** フォルダのファイルを「名前:種類のタグ」で ',' でつないだ文字列(試験の比較用。タグが空なら名前だけ) */
	std::string JoinFileNames(const editor::AssetFolder& folder)
	{
		std::string text;
		for (const editor::AssetEntry& file : folder.files) {
			if (!text.empty()) text += ",";
			text += file.name;
			const std::string tag = editor::AssetCatalog::GetKindTag(file.kind);
			if (!tag.empty()) text += ":" + tag;
		}
		return text;
	}


	/** 実際の文字列が期待と同じか確かめ、違えば detail に残す */
	bool ExpectText(std::string& detail, const char* label, const std::string& actual, const std::string& expected)
	{
		if (actual == expected) return true;
		detail += std::string(label) + " 期待 [" + expected + "] 実際 [" + actual + "] ";
		return false;
	}


	/** T15 (a) AssetCatalog: TestData/T15_Assets の木を読み、木の形・並び・種類・隠しファイル・FindFolder を確かめる */
	void RunAssetCatalogTest(TestResults& results)
	{
		const std::string name = "T15 (a) AssetCatalog";
		const std::string root = std::string(TEST_DATA_DIR) + "/" + T15_ASSETS_DIR;

		editor::AssetCatalog catalog(root);
		const bool wasLoadedBefore = catalog.IsLoaded();
		const bool refreshed       = catalog.Refresh();

		std::string detail;
		bool        passed = true;

		if (wasLoadedBefore || !refreshed || !catalog.IsLoaded()) {
			detail += "Refresh / IsLoaded ";
			passed = false;
		}
		passed &= ExpectText(detail, "根のパス", catalog.GetRoot(), root);

		const editor::AssetFolder& tree = catalog.GetTree();
		passed &= ExpectText(detail, "根の path", tree.path, root);

		// 根: フォルダは misc, Models, Textures(大文字小文字を無視した順)。.hidden_dir は出ない
		passed &= ExpectText(detail, "根のフォルダ", JoinFolderNames(tree), "misc,Models,Textures");
		// 根のファイル: .hidden は出ない。None の Note.txt は一覧に出る
		passed &= ExpectText(detail, "根のファイル", JoinFileNames(tree),
			"Enemy.prefab.json:[P],Fire.particle:[FX],Hit.wav:[A],Note.txt,Stage.level.json:[L]");

		const editor::AssetFolder* models   = catalog.FindFolder(root + "/Models");
		const editor::AssetFolder* sub      = catalog.FindFolder(root + "/Models/Sub");
		const editor::AssetFolder* misc     = catalog.FindFolder(root + "/misc");
		const editor::AssetFolder* textures = catalog.FindFolder(root + "/Textures");
		if (models == nullptr || sub == nullptr || misc == nullptr || textures == nullptr) {
			detail += "FindFolder が見つからない ";
			passed = false;
		} else {
			passed &= ExpectText(detail, "Models のフォルダ", JoinFolderNames(*models), "Sub");
			passed &= ExpectText(detail, "Models のファイル", JoinFileNames(*models), "Hero.fbx:[M]");
			passed &= ExpectText(detail, "Sub のファイル", JoinFileNames(*sub), "Old.tkm:[M]");
			passed &= ExpectText(detail, "misc のファイル", JoinFileNames(*misc), "Beep.ogg:[A]");
			// A.png と b.png の並び(大文字小文字を無視)と、大文字の拡張子 .DDS
			passed &= ExpectText(detail, "Textures のファイル", JoinFileNames(*textures), "A.png:[T],b.png:[T],c.DDS:[T]");
			passed &= ExpectText(detail, "Sub の path", sub->path, root + "/Models/Sub");
			passed &= ExpectText(detail, "Sub の name", sub->name, "Sub");
			if (!textures->files.empty()) {
				passed &= ExpectText(detail, "ファイルの path", textures->files[0].path, root + "/Textures/A.png");
			}
		}

		// FindFolder: 根自身は見つかり、無いパス・ファイル・前方一致だけのパス・空は nullptr
		if (catalog.FindFolder(root) != &tree) {
			detail += "FindFolder(根) ";
			passed = false;
		}
		if (catalog.FindFolder(root + "/Mod") != nullptr || catalog.FindFolder(root + "/Nothing") != nullptr
			|| catalog.FindFolder(root + "/Textures/A.png") != nullptr || catalog.FindFolder(root + "/.hidden_dir") != nullptr
			|| catalog.FindFolder(std::string()) != nullptr) {
			detail += "FindFolder(無いパス) ";
			passed = false;
		}

		// 読み直しても同じ(Refresh は木を作り直す)
		if (!catalog.Refresh() || JoinFolderNames(catalog.GetTree()) != "misc,Models,Textures") {
			detail += "再 Refresh ";
			passed = false;
		}

		// 根が無いときは空の木にして false
		editor::AssetCatalog missing(root + "/NoSuchFolder");
		if (missing.Refresh() || !missing.IsLoaded() || !missing.GetTree().folders.empty() || !missing.GetTree().files.empty()) {
			detail += "根が無いとき ";
			passed = false;
		}

		// 根がファイルのときも false
		editor::AssetCatalog notFolder(root + "/Note.txt");
		if (notFolder.Refresh()) {
			detail += "根がファイルのとき ";
			passed = false;
		}

		Report(results, name, passed, detail);
	}


#ifdef AQ_DEBUG_IMGUI
	/** T15 (b) の試験用 Level と、その中のノードの名前 */
	static constexpr const char* T15_PREFAB_LEVEL = "T15_Prefab.level.json";


	/** T15 (b): ファイル名の決定(SanitizeFileName / FindFreePrefabPath / ReferenceNameFromPath) */
	void RunPrefabFileNameTest(TestResults& results, const std::filesystem::path& tempRoot)
	{
		namespace fs = std::filesystem;

		const std::string name = "T15 (b) ファイル名";

		struct SanitizeCase
		{
			const char* label;
			std::string input;
			std::string expected;
		};
		const SanitizeCase sanitizeCases[] = {
			{ "そのまま",         "Enemy",                  "Enemy" },
			{ "禁止文字",         "a\\b/c:d*e?f\"g<h>i|j",  "a_b_c_d_e_f_g_h_i_j" },
			{ "制御文字",         std::string("a\tb\x01" "c"), "a_b_c" },
			{ "前後の空白",       "  Name \t",              "Name" },
			{ "途中の空白は残す", "My Node",                "My Node" },
			{ "空",               "",                       "Node" },
			{ "空白だけ",         " \t ",                   "Node" },
			{ "日本語",           "敵 キャラ",              "敵 キャラ" },
		};
		for (const SanitizeCase& c : sanitizeCases) {
			const std::string actual = editor::PrefabAuthoring::SanitizeFileName(c.input);
			Report(results, name + " SanitizeFileName " + c.label, actual == c.expected, "期待 [" + c.expected + "] / 実際 [" + actual + "]");
		}

		// FindFreePrefabPath: 既存のファイルがあれば _1 _2 と進み、上書きしない
		std::error_code ec;
		const fs::path  folder = tempRoot / "free";
		fs::create_directories(folder, ec);
		const std::string folderText = folder.generic_string();
		auto touch = [&](const std::string& fileName) {
			std::ofstream ofs((folder / fileName).string(), std::ios::binary);
			ofs << "{}";
		};

		const std::string empty    = editor::PrefabAuthoring::FindFreePrefabPath(folderText, "Foo");
		Report(results, name + " FindFreePrefabPath 空き", empty == folderText + "/Foo.prefab.json", "実際 [" + empty + "]");
		touch("Foo.prefab.json");
		const std::string first    = editor::PrefabAuthoring::FindFreePrefabPath(folderText, "Foo");
		Report(results, name + " FindFreePrefabPath _1", first == folderText + "/Foo_1.prefab.json", "実際 [" + first + "]");
		touch("Foo_1.prefab.json");
		const std::string second   = editor::PrefabAuthoring::FindFreePrefabPath(folderText + "/", "Foo");
		Report(results, name + " FindFreePrefabPath _2(末尾の / あり)", second == folderText + "/Foo_2.prefab.json", "実際 [" + second + "]");
		const std::string sanitized = editor::PrefabAuthoring::FindFreePrefabPath(folderText, "a/b");
		Report(results, name + " FindFreePrefabPath 禁止文字", sanitized == folderText + "/a_b.prefab.json", "実際 [" + sanitized + "]");

		// ReferenceNameFromPath
		struct NameCase
		{
			const char* path;
			const char* expected;
		};
		const NameCase nameCases[] = {
			{ "Assets/Prefabs/Enemy.prefab.json", "Enemy" },
			{ "Enemy.prefab.json",                "Enemy" },
			{ "Assets\\Prefabs\\Enemy.Prefab.JSON", "Enemy" },
			{ "Assets/Prefabs/Plain.json",        "Plain.json" },
			{ "Assets/Prefabs/Two.prefab.json.prefab.json", "Two.prefab.json" },
		};
		for (const NameCase& c : nameCases) {
			const std::string actual = editor::PrefabAuthoring::ReferenceNameFromPath(c.path);
			Report(results, std::string(name) + " ReferenceNameFromPath " + c.path, actual == c.expected, std::string("実際 [") + actual + "]");
		}
	}


	/** T15 (b): パスの計算(MakeReferencePath / RebaseReference) */
	void RunPrefabReferencePathTest(TestResults& results)
	{
		namespace fs = std::filesystem;

		const std::string name = "T15 (b) 参照パス";

		std::error_code ec;
		const std::string currentDir = fs::current_path(ec).generic_string();

		struct MakeCase
		{
			const char* label;
			std::string baseDir;
			std::string assetPath;
			std::string expected;
		};
		const MakeCase makeCases[] = {
			{ "baseDir 空",                   "",              "Assets/Prefabs/X.prefab.json",        "Assets/Prefabs/X.prefab.json" },
			{ "同じフォルダ",                 "Assets/Levels", "Assets/Levels/X.prefab.json",         "X.prefab.json" },
			{ "子のフォルダ",                 "Assets/Levels", "Assets/Levels/Sub/X.prefab.json",     "Sub/X.prefab.json" },
			{ "兄弟フォルダ",                 "Assets/Levels", "Assets/Prefabs/X.prefab.json",        "../Prefabs/X.prefab.json" },
			{ "baseDir 末尾の /",             "Assets/Levels/", "Assets/Prefabs/X.prefab.json",       "../Prefabs/X.prefab.json" },
			{ "'\\' 区切り",                  "Assets\\Levels", "Assets\\Prefabs\\X.prefab.json",     "../Prefabs/X.prefab.json" },
			{ "両方絶対",                     "/a/b/Levels",   "/a/c/X.prefab.json",                  "../../c/X.prefab.json" },
			{ "baseDir 絶対・asset 相対",     currentDir + "/Assets/Levels", "Assets/Prefabs/X.prefab.json", "../Prefabs/X.prefab.json" },
			{ "baseDir 相対・asset 絶対",     "Assets/Levels", currentDir + "/Assets/Prefabs/X.prefab.json", "../Prefabs/X.prefab.json" },
		};
		for (const MakeCase& c : makeCases) {
			const std::string actual = editor::PrefabAuthoring::MakeReferencePath(c.baseDir, c.assetPath);
			Report(results, name + " MakeReferencePath " + c.label, actual == c.expected, "期待 [" + c.expected + "] / 実際 [" + actual + "]");
		}

		struct RebaseCase
		{
			const char* label;
			std::string ref;
			std::string fromDir;
			std::string toDir;
			std::string expected;
		};
		const RebaseCase rebaseCases[] = {
			{ "同じ階層のまま",               "T6_Base.prefab.json",        "Tools/TestData", "Tools/TestData",     "T6_Base.prefab.json" },
			{ "1 つ深いフォルダへ",           "T6_Base.prefab.json",        "Tools/TestData", "Tools/TestData/sub", "../T6_Base.prefab.json" },
			{ "兄弟のフォルダへ",             "../Prefabs/X.prefab.json",   "Assets/Levels",  "Assets/Prefabs/Sub", "../X.prefab.json" },
			{ "子のフォルダを指す",           "Sub/X.prefab.json",          "Assets/Levels",  "Assets/Other",       "../Levels/Sub/X.prefab.json" },
			{ "絶対はそのまま",               "/a/b/X.prefab.json",         "Assets/Levels",  "Assets/Other",       "/a/b/X.prefab.json" },
			{ "ドライブ付きの絶対はそのまま", "C:/a/X.prefab.json",        "Assets/Levels",  "Assets/Other",       "C:/a/X.prefab.json" },
			{ "fromDir 空(作業ディレクトリ基準)", "Assets/Prefabs/X.prefab.json", "",         "Assets/Levels",      "../Prefabs/X.prefab.json" },
			{ "toDir 空(作業ディレクトリ基準へ)", "X.prefab.json",         "Assets/Levels",  "",                   "Assets/Levels/X.prefab.json" },
		};
		for (const RebaseCase& c : rebaseCases) {
			const std::string actual = editor::PrefabAuthoring::RebaseReference(c.ref, c.fromDir, c.toDir);
			Report(results, name + " RebaseReference " + c.label, actual == c.expected, "期待 [" + c.expected + "] / 実際 [" + actual + "]");
		}

		Report(results, name + " IsAbsoluteReference",
			editor::PrefabAuthoring::IsAbsoluteReference("/a") && editor::PrefabAuthoring::IsAbsoluteReference("C:\\a")
			&& !editor::PrefabAuthoring::IsAbsoluteReference("a/b") && !editor::PrefabAuthoring::IsAbsoluteReference("../a")
			&& !editor::PrefabAuthoring::IsAbsoluteReference(""), std::string());
	}


	/** PrefabNodeData を根から全子孫まで比べる(名前・子の数と順序・components)。違えば理由を返す(同じなら空) */
	std::string ComparePrefabNodes(const aq::ecs::PrefabNodeData& a, const aq::ecs::PrefabNodeData& b, const std::string& path)
	{
		if (a.name != b.name) return path + " の名前 [" + a.name + "] / [" + b.name + "]";
		if (!JsonEqualsExact(a.components, b.components)) {
			return path + " の components: " + StringifyOneLine(a.components) + " / " + StringifyOneLine(b.components);
		}
		if (a.children.size() != b.children.size()) {
			return path + " の子の数 " + std::to_string(a.children.size()) + " / " + std::to_string(b.children.size());
		}
		for (size_t i = 0; i < a.children.size(); ++i) {
			const std::string reason = ComparePrefabNodes(a.children[i], b.children[i], path + "/" + a.children[i].name);
			if (!reason.empty()) return reason;
		}
		return std::string();
	}


	/** PrefabNodeData の子から名前で探す(無ければ nullptr) */
	const aq::ecs::PrefabNodeData* FindPrefabChild(const aq::ecs::PrefabNodeData& node, const std::string& childName)
	{
		for (const aq::ecs::PrefabNodeData& child : node.children) {
			if (child.name == childName) return &child;
		}
		return nullptr;
	}


	/** 一時フォルダの下のファイルの数(再帰) */
	size_t CountFiles(const std::filesystem::path& root)
	{
		std::error_code ec;
		size_t          count = 0;
		for (std::filesystem::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
			if (it->is_regular_file()) ++count;
		}
		return count;
	}


	/** T15 (b): CreatePrefabFromNode。別のディレクトリへ書き、参照の書き換えと読み直した結果を確かめる */
	void RunPrefabCreateTest(TestResults& results, const std::filesystem::path& tempRoot)
	{
		namespace fs = std::filesystem;

		const std::string name = "T15 (b) CreatePrefabFromNode";

		aq::level::LevelEditModel model;
		if (!model.LoadFile(std::string(TEST_DATA_DIR) + "/" + T15_PREFAB_LEVEL)) {
			Report(results, name, false, "試験用 Level を読み込めない");
			return;
		}
		const std::string baseDir = model.GetBaseDir();

		std::error_code ec;
		const fs::path  subDir = tempRoot / "create" / "sub";
		fs::create_directories(subDir, ec);
		const std::string subText = subDir.generic_string();

		// 参照ノードそのもの・無い ID・ID 0 は false でファイルを作らない
		{
			const size_t filesBefore = CountFiles(tempRoot / "create");
			bool         allRejected = true;
			std::string  detail;
			const uint32_t ids[] = { IdOf(model, "RefPlain"), IdOf(model, "RefExtra"), 0xFFFFFFu, 0u };
			for (const uint32_t id : ids) {
				std::string path  = "untouched";
				std::string error;
				if (editor::PrefabAuthoring::CreatePrefabFromNode(model, id, subText, path, &error)) { allRejected = false; detail += "true を返した ID " + std::to_string(id) + " "; }
				else if (error.empty() || path != "untouched") { allRejected = false; detail += "error が空 / outPath を触った ID " + std::to_string(id) + " "; }
			}
			if (CountFiles(tempRoot / "create") != filesBefore) { allRejected = false; detail += "ファイルが作られた "; }
			Report(results, name + " 参照ノード・無い ID は false", allRejected, detail);
		}

		// Group から作る
		const uint32_t groupId = IdOf(model, "Group");
		const JsonValue modelBefore = model.ToJson();
		std::string outPath;
		std::string error;
		const bool  created = editor::PrefabAuthoring::CreatePrefabFromNode(model, groupId, subText, outPath, &error);
		Report(results, name + " 作成", created && outPath == subText + "/Group.prefab.json" && fs::exists(fs::path(outPath), ec),
			created ? "outPath [" + outPath + "]" : error);
		if (!created) return;
		Report(results, name + " モデルを変えない", JsonEqualsExact(modelBefore, model.ToJson()), "ToJson が変わった");

		// 同じノードからもう一度作ると、上書きせず _1
		{
			std::string secondPath;
			const bool  second = editor::PrefabAuthoring::CreatePrefabFromNode(model, groupId, subText, secondPath, &error);
			Report(results, name + " 2 回目は上書きしない", second && secondPath == subText + "/Group_1.prefab.json", second ? secondPath : error);
		}

		// 書いた JSON の参照が sub/ から見て TestData を指す(overrides.children の中も)
		const JsonValue written = aq::util::JsonParser::ParseFile(outPath.c_str());
		const fs::path  expectedTarget = (fs::path(baseDir) / "T6_Base.prefab.json").lexically_normal();
		// 一時フォルダと試験データのドライブが違う(Windows で C: と Z: など)と相対パスを作れないので、
		// MakeReferencePath と同じく絶対パスへ落ちることを期待する。同じドライブなら今までどおり相対を期待する
		const bool canBeRelative = !expectedTarget.lexically_relative(subDir.lexically_normal()).empty();
		auto pointsToBase = [&](const JsonValue& ref) {
			if (!ref.IsString()) return false;
			if (!canBeRelative) {
				return editor::PrefabAuthoring::IsAbsoluteReference(ref.AsString()) && fs::path(ref.AsString()).lexically_normal() == expectedTarget;
			}
			if (editor::PrefabAuthoring::IsAbsoluteReference(ref.AsString())) return false;
			return (subDir / ref.AsString()).lexically_normal() == expectedTarget;
		};
		const JsonValue& childrenJson = written["children"];
		const bool       shapeOk      = written.IsObject() && childrenJson.IsArray() && childrenJson.Size() == 3;
		Report(results, name + " 書いた JSON の形", shapeOk, "children が 3 つではない: " + StringifyOneLine(written));
		if (shapeOk) {
			Report(results, name + " RefPlain の prefab が書き換わる", pointsToBase(childrenJson[0]["prefab"]),
				"prefab [" + childrenJson[0]["prefab"].AsString() + "]");
			Report(results, name + " RefExtra の prefab が書き換わる", pointsToBase(childrenJson[1]["prefab"]),
				"prefab [" + childrenJson[1]["prefab"].AsString() + "]");
			const JsonValue& extra = childrenJson[1]["overrides"]["children"][0];
			Report(results, name + " overrides.children の prefab が書き換わる", extra["name"].AsString() == "Extra" && pointsToBase(extra["prefab"]),
				"prefab [" + extra["prefab"].AsString() + "]");
			Report(results, name + " 元の相対のままではない", childrenJson[0]["prefab"].AsString() != "T6_Base.prefab.json", std::string());
		}

		// 読み直した PrefabData が、元の Level の基準で解決した PrefabData と同じ
		// (読めないファイルの ParseFile はアセットパスの候補を探すときに Engine を引くので、その間だけ Engine を作る)
		const bool engineCreatedHere = !aq::Engine::IsCreated();
		if (engineCreatedHere) aq::Engine::Create();
		{
			const aq::ecs::Prefab loaded   = aq::ecs::PrefabSerializer::Load(outPath.c_str());
			const aq::ecs::Prefab expected = aq::ecs::PrefabSerializer::FromJson(aq::ecs::PrefabNodeToJson(*model.FindNode(groupId)), baseDir.c_str());
			if (loaded.Data() == nullptr || expected.Data() == nullptr) {
				Report(results, name + " 読み直した PrefabData", false, "Prefab を作れない");
			} else {
				const std::string reason = ComparePrefabNodes(loaded.Data()->root, expected.Data()->root, loaded.Data()->root.name);
				Report(results, name + " 読み直した PrefabData が元の解決結果と同じ", reason.empty(), reason);

				// 参照先が読めずに欠けるのを見逃さない: (1)(2) の子に T6_Base 由来の Spawner と ChildA / ChildB がある
				const aq::ecs::PrefabNodeData& root = loaded.Data()->root;
				for (const char* refName : { "RefPlain", "RefExtra" }) {
					const aq::ecs::PrefabNodeData* node = FindPrefabChild(root, refName);
					const bool ok = node != nullptr && node->components.Contains("Spawner")
						&& FindPrefabChild(*node, "ChildA") != nullptr && FindPrefabChild(*node, "ChildB") != nullptr;
					Report(results, name + " " + refName + " に T6_Base の Spawner と子がある", ok, ok ? std::string() : "欠けている");
				}
				const aq::ecs::PrefabNodeData* refExtra = FindPrefabChild(root, "RefExtra");
				const aq::ecs::PrefabNodeData* extra    = refExtra ? FindPrefabChild(*refExtra, "Extra") : nullptr;
				Report(results, name + " overrides.children で足した Extra に T6_Base の Spawner がある",
					extra != nullptr && extra->components.Contains("Spawner"), "Extra が無い / Spawner が無い");
			}
		}
		if (engineCreatedHere) aq::Engine::Release();
	}


	/** T15 (b): ReplaceWithReferenceCommand と CreateReferenceNodeCommand の実行・取り消し・やり直し */
	void RunPrefabCommandTest(TestResults& results)
	{
		const std::string name = "T15 (b) コマンド";
		const std::string path = std::string(TEST_DATA_DIR) + "/" + T15_PREFAB_LEVEL;
		const char*       ref  = "T6_Base.prefab.json";

		// ReplaceWithReferenceCommand
		{
			aq::level::LevelEditModel model;
			if (!model.LoadFile(path)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }

			const uint32_t groupId      = IdOf(model, "Group");
			const uint32_t solidId      = IdOf(model, "Solid");
			const uint32_t solidChildId = IdOf(model, "SolidChild");
			const JsonValue original    = model.ToJson();

			editor::ReplaceWithReferenceCommand command(groupId, ref, "GroupRef");
			if (std::string(command.GetName()) != "Make Prefab") Report(results, name + " Replace GetName", false, command.GetName());

			const bool executed = command.Execute(model);
			const uint32_t refId = command.GetReferenceId();
			const JsonValue executedJson = model.ToJson();
			const aq::ecs::PrefabEditNode* refNode = model.FindNode(refId);
			const bool replaced = executed && refId != 0 && refNode != nullptr && refNode->name == "GroupRef" && refNode->prefabRef == ref
				&& refNode->components.empty() && refNode->children.empty()
				&& model.FindNode(groupId) == nullptr && model.FindNode(solidId) == nullptr && model.FindNode(solidChildId) == nullptr
				&& executedJson["entities"].Size() == 1 && executedJson["entities"][0]["prefab"].AsString() == ref;
			Report(results, name + " Replace 実行", replaced, "参照ノードに置き換わっていない: " + StringifyOneLine(executedJson));

			const bool undone = command.Undo(model);
			const bool restored = undone && JsonEqualsExact(original, model.ToJson()) && model.FindNode(refId) == nullptr
				&& model.FindNode(groupId) != nullptr && model.FindNode(groupId)->name == "Group"
				&& model.FindNode(solidId) != nullptr && model.FindNode(solidChildId) != nullptr && model.FindNode(solidChildId)->name == "SolidChild";
			Report(results, name + " Replace 取り消し(JSON と子孫の ID が戻る)", restored, undone ? "ToJson / ID が元と違う" : "false を返した");

			const bool redone = command.Execute(model);
			const bool again  = redone && command.GetReferenceId() == refId && JsonEqualsExact(executedJson, model.ToJson())
				&& model.FindNode(refId) != nullptr && model.FindNode(groupId) == nullptr;
			Report(results, name + " Replace やり直し(参照ノードの ID が同じ)", again, redone ? "ID / JSON が実行後と違う" : "false を返した");

			// もう一度取り消して、元に戻る
			const bool undoneAgain = command.Undo(model) && JsonEqualsExact(original, model.ToJson());
			Report(results, name + " Replace 2 回目の取り消し", undoneAgain, "元に戻らない");
		}

		// 参照ノードは置き換えない・無い ID・空の参照先は false でモデルを変えない
		{
			aq::level::LevelEditModel model;
			if (!model.LoadFile(path)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			const JsonValue original = model.ToJson();

			bool        rejected = true;
			std::string detail;
			const struct { uint32_t id; const char* ref; const char* label; } cases[] = {
				{ IdOf(model, "RefPlain"), ref, "RefPlain " },
				{ IdOf(model, "RefExtra"), ref, "RefExtra " },
				{ 0xFFFFFFu,               ref, "無い ID " },
				{ IdOf(model, "Solid"),    "",  "空の参照先 " },
			};
			for (const auto& c : cases) {
				editor::ReplaceWithReferenceCommand command(c.id, c.ref, "X");
				if (command.Execute(model)) { rejected = false; detail += std::string("true を返した: ") + c.label; }
				if (!JsonEqualsExact(original, model.ToJson())) { rejected = false; detail += std::string("モデルが変わった: ") + c.label; }
			}
			Report(results, name + " Replace 参照ノード・無い ID は false でモデルを変えない", rejected, detail);
		}

		// CreateReferenceNodeCommand
		{
			aq::level::LevelEditModel model;
			if (!model.LoadFile(path)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }

			const uint32_t groupId   = IdOf(model, "Group");
			const JsonValue original = model.ToJson();

			editor::CreateReferenceNodeCommand command(aq::level::NodeParent{ groupId, -1 }, 1, "Placed", ref);
			if (std::string(command.GetName()) != "Place Prefab") Report(results, name + " Place GetName", false, command.GetName());

			const bool executed = command.Execute(model);
			const uint32_t createdId = command.GetCreatedId();
			const JsonValue executedJson = model.ToJson();
			const aq::ecs::PrefabEditNode* group   = model.FindNode(groupId);
			const aq::ecs::PrefabEditNode* created = model.FindNode(createdId);
			const bool placed = executed && createdId != 0 && created != nullptr && created->prefabRef == ref && created->name == "Placed"
				&& created->components.empty() && group != nullptr && group->children.size() == 4 && group->children[1].get() == created;
			Report(results, name + " Place 実行", placed, "参照ノードが 1 番目に置かれていない: " + StringifyOneLine(executedJson));

			const bool undone = command.Undo(model);
			Report(results, name + " Place 取り消し", undone && JsonEqualsExact(original, model.ToJson()) && model.FindNode(createdId) == nullptr,
				undone ? "ToJson が元と違う" : "false を返した");

			const bool redone = command.Execute(model);
			Report(results, name + " Place やり直し(ID が同じ)", redone && command.GetCreatedId() == createdId && JsonEqualsExact(executedJson, model.ToJson()),
				redone ? "ID / JSON が実行後と違う" : "false を返した");

			// 参照ノードの下・無い親・空の参照先へは作れない
			const JsonValue current = model.ToJson();
			bool        rejected = true;
			std::string detail;
			const struct { aq::level::NodeParent parent; const char* ref; const char* label; } cases[] = {
				{ aq::level::NodeParent{ IdOf(model, "RefPlain"), -1 }, ref, "参照ノードの下 " },
				{ aq::level::NodeParent{ createdId, -1 },               ref, "置いた参照ノードの下 " },
				{ aq::level::NodeParent{ 0xFFFFFFu, -1 },               ref, "無い親 " },
				{ aq::level::NodeParent{ groupId, -1 },                 "",  "空の参照先 " },
			};
			for (const auto& c : cases) {
				editor::CreateReferenceNodeCommand rejectedCommand(c.parent, editor::NODE_INDEX_APPEND, "X", c.ref);
				if (rejectedCommand.Execute(model)) { rejected = false; detail += std::string("true を返した: ") + c.label; }
				if (!JsonEqualsExact(current, model.ToJson())) { rejected = false; detail += std::string("モデルが変わった: ") + c.label; }
			}
			Report(results, name + " Place 参照ノードの下・無い親は false", rejected, detail);
		}
	}


	/** T15 (b): ファイル名・パスの計算・Prefab の作成・コマンド。一時フォルダは最後に消す */
	void RunPrefabAuthoringTests(TestResults& results)
	{
		namespace fs = std::filesystem;

		std::error_code ec;
		fs::path        tempRoot = fs::temp_directory_path(ec) / "ReflectionTest_T15_Prefab";
		fs::remove_all(tempRoot, ec);
		fs::create_directories(tempRoot, ec);

		// 字句だけで作る相対パス(../ の列)は、途中にシンボリックリンクがあると実際のファイルシステムでずれる
		// (macOS の /var は /private/var へのリンク)。読み直す試験が正しく解決できるよう、リンクを解いた絶対パスにする
		const fs::path canonicalRoot = fs::canonical(tempRoot, ec);
		if (!ec) tempRoot = canonicalRoot;

		RunPrefabFileNameTest(results, tempRoot);
		RunPrefabReferencePathTest(results);
		RunPrefabCreateTest(results, tempRoot);
		RunPrefabCommandTest(results);

		fs::remove_all(tempRoot, ec);
	}
#endif


	/**
	 * T15 アセットの一覧とドラッグ(E9)
	 *
	 * (a) は Editor の AssetCatalog.cpp を直接コンパイルして使う(ImGui に依らないので全構成)。
	 * (b)(E9b。Debug のみ)は Editor の PrefabAuthoring.cpp と NodeCommands.cpp を直接コンパイルして使う
	 */
	void RunAssetTests(TestResults& results)
	{
		RunAssetClassifyTest(results);
		RunAssetCatalogTest(results);
#ifdef AQ_DEBUG_IMGUI
		RunPrefabAuthoringTests(results);
#else
		std::printf("        T15 (b): AQ_DEBUG_IMGUI が無い構成(Release)なので行わない(LevelEditModel が無い)\n");
#endif
	}


	/** T16 (a) のレイと箱の例 1 件 */
	struct RayBoxCase
	{
		const char* name;
		aq::math::Vector3 origin;
		aq::math::Vector3 direction;
		bool  expectedHit;
		float expectedDistance;
	};


	/** T16 (a) IntersectRayAABB: 当たる・外れる・始点が中・軸に平行・後ろ向き・空の箱 */
	void RunRayAABBTest(TestResults& results)
	{
		using aq::math::AABB;
		using aq::math::Ray;
		using aq::math::Vector3;

		// 中心 (0,0,0)、半分の大きさ (1,1,1) の箱
		const AABB box(Vector3(0.0f, 0.0f, 0.0f), Vector3(1.0f, 1.0f, 1.0f));
		const float invSqrt2 = 0.70710678f;

		const RayBoxCase cases[] = {
			{ "正面から当たる",               Vector3(0.0f, 0.0f, -5.0f), Vector3(0.0f, 0.0f, 1.0f),  true,  4.0f },
			{ "斜めに角をかすめず当たる",     Vector3(-5.0f, 0.0f, -5.0f), Vector3(invSqrt2, 0.0f, invSqrt2), true, 4.0f * 1.41421356f },
			{ "横へ外れる",                   Vector3(3.0f, 0.0f, -5.0f), Vector3(0.0f, 0.0f, 1.0f),  false, 0.0f },
			{ "始点が箱の中なら距離 0",       Vector3(0.5f, 0.0f, 0.0f),  Vector3(0.0f, 1.0f, 0.0f),  true,  0.0f },
			{ "軸に平行で範囲の中",           Vector3(0.5f, 0.5f, -3.0f), Vector3(0.0f, 0.0f, 1.0f),  true,  2.0f },
			{ "軸に平行で範囲の外",           Vector3(1.5f, 0.0f, -3.0f), Vector3(0.0f, 0.0f, 1.0f),  false, 0.0f },
			{ "後ろ向きは外れ",               Vector3(0.0f, 0.0f, -5.0f), Vector3(0.0f, 0.0f, -1.0f), false, 0.0f },
			{ "箱の後ろから離れる向きは外れ", Vector3(0.0f, 0.0f, 5.0f),  Vector3(0.0f, 0.0f, 1.0f),  false, 0.0f },
			{ "上から当たる",                 Vector3(0.0f, 10.0f, 0.0f), Vector3(0.0f, -1.0f, 0.0f), true,  9.0f },
		};

		for (const RayBoxCase& c : cases) {
			float distance = -1.0f;
			const bool  hit    = aq::math::IntersectRayAABB(Ray(c.origin, c.direction), box, distance);
			const bool  passed = (hit == c.expectedHit) && (!hit || std::fabs(distance - c.expectedDistance) < 1e-4f);
			Report(results, std::string("T16 (a) IntersectRayAABB ") + c.name, passed,
				passed ? std::string() : "当たり " + std::to_string(hit) + " 距離 " + std::to_string(distance));
		}

		// 空の箱(FromMinMax で潰れた状態)は外れ
		{
			AABB empty;
			empty.extent = Vector3(-1.0f, -1.0f, -1.0f);
			float distance = 0.0f;
			const bool hit = aq::math::IntersectRayAABB(Ray(Vector3(0.0f, 0.0f, -5.0f), Vector3(0.0f, 0.0f, 1.0f)), empty, distance);
			Report(results, "T16 (a) IntersectRayAABB 空の箱", !hit, hit ? "当たった" : std::string());
		}

		// 外れたとき outDistance は変えない
		{
			float distance = 123.0f;
			aq::math::IntersectRayAABB(Ray(Vector3(3.0f, 0.0f, -5.0f), Vector3(0.0f, 0.0f, 1.0f)), box, distance);
			Report(results, "T16 (a) IntersectRayAABB 外れで距離を変えない", distance == 123.0f, std::string());
		}
	}


	/** T16 (a) ScreenPointToRay と WorldToClip の往復: 画面の中央・四隅・いくつかの点で、レイの上の点を写すと元の正規化座標に戻る */
	void RunCameraRoundTripTest(TestResults& results)
	{
		aq::Camera camera;
		camera.SetPosition(aq::math::Vector3(3.0f, 10.0f, -20.0f));
		camera.SetTarget(aq::math::Vector3(1.0f, 0.5f, 2.0f));
		camera.SetViewAngle(aq::math::DegToRadian(60.0f));
		camera.SetNear(0.1f);
		camera.SetFar(1000.0f);
		camera.SetAspect(16.0f / 9.0f);
		camera.Update();

		const float points[][2] = {
			{ 0.5f, 0.5f }, { 0.0f, 0.0f }, { 1.0f, 0.0f }, { 0.0f, 1.0f }, { 1.0f, 1.0f }, { 0.25f, 0.8f }, { 0.9f, 0.3f },
		};
		const float distances[] = { 1.0f, 25.0f, 400.0f };

		bool        passed = true;
		std::string detail;
		for (const auto& p : points) {
			const aq::math::Ray ray = camera.ScreenPointToRay(p[0], p[1]);
			// 向きは正規化されている
			const float length = std::sqrt(ray.direction.x * ray.direction.x + ray.direction.y * ray.direction.y + ray.direction.z * ray.direction.z);
			if (std::fabs(length - 1.0f) > 1e-4f) {
				passed = false;
				detail = "向きが正規化されていない (" + std::to_string(p[0]) + ", " + std::to_string(p[1]) + ")";
				break;
			}
			for (const float t : distances) {
				const aq::math::Vector3 world = ray.origin + ray.direction * t;
				const aq::math::Vector4 clip  = camera.WorldToClip(world);
				const float u = (clip.x / clip.w + 1.0f) * 0.5f;
				const float v = (1.0f - clip.y / clip.w) * 0.5f;
				if (std::fabs(u - p[0]) > 1e-4f || std::fabs(v - p[1]) > 1e-4f) {
					passed = false;
					detail = "(" + std::to_string(p[0]) + ", " + std::to_string(p[1]) + ") 距離 " + std::to_string(t)
						+ " → (" + std::to_string(u) + ", " + std::to_string(v) + ")";
				}
			}
		}
		Report(results, "T16 (a) ScreenPointToRay と WorldToClip の往復", passed, detail);

		// 画面の中央のレイはカメラの前方向(注視点の方向)で、始点は近平面上(カメラから near だけ前)
		{
			const aq::math::Ray ray = camera.ScreenPointToRay(0.5f, 0.5f);
			aq::math::Vector3 forward = aq::math::Vector3(1.0f, 0.5f, 2.0f) - camera.GetPosition();
			forward.TryNormalize();
			const aq::math::Vector3 toOrigin = ray.origin - camera.GetPosition();
			const float dot = toOrigin.x * forward.x + toOrigin.y * forward.y + toOrigin.z * forward.z;
			const float aligned = ray.direction.x * forward.x + ray.direction.y * forward.y + ray.direction.z * forward.z;
			const bool centerPassed = std::fabs(dot - 0.1f) < 1e-3f && aligned > 0.9999f;
			Report(results, "T16 (a) ScreenPointToRay 中央のレイ", centerPassed,
				centerPassed ? std::string() : "近平面までの距離 " + std::to_string(dot) + " 前方向との一致 " + std::to_string(aligned));
		}

		// 近い面より手前の点はクリップ空間の z が負、奥の点は z が [0, w]
		{
			const aq::math::Vector3 forward = aq::math::Vector3(1.0f, 0.5f, 2.0f) - camera.GetPosition();
			aq::math::Vector3 dir = forward;
			dir.TryNormalize();
			const aq::math::Vector4 behind = camera.WorldToClip(camera.GetPosition() - dir * 5.0f);
			const aq::math::Vector4 ahead  = camera.WorldToClip(camera.GetPosition() + dir * 5.0f);
			const bool depthPassed = behind.z < 0.0f && ahead.z >= 0.0f && ahead.z <= ahead.w;
			Report(results, "T16 (a) WorldToClip の深度", depthPassed, depthPassed ? std::string() : "手前 z " + std::to_string(behind.z) + " 奥 z " + std::to_string(ahead.z));
		}
	}


#ifdef AQ_DEBUG_IMGUI
	/** nodes とその子孫のうち、実体ノード(参照ノードでない)を out へ集める */
	void CollectPlainNodes(const std::vector<std::unique_ptr<PrefabEditNode>>& nodes, std::vector<const PrefabEditNode*>& out)
	{
		for (const auto& node : nodes) {
			if (node->prefabRef.empty()) out.push_back(node.get());
			CollectPlainNodes(node->children, out);
		}
	}


	/** root とその子孫(ECS の親子)のハンドルを前順で out へ集める */
	void CollectEntitySubtree(const aq::ecs::EntityHandle root, std::vector<aq::ecs::EntityHandle>& out)
	{
		out.push_back(root);
		for (const aq::ecs::EntityHandle child : aq::ecs::EntityContext::Get().GetChildren(root)) {
			CollectEntitySubtree(child, out);
		}
	}


	/**
	 * T16 (b) ノードとエンティティの対応表(E11b。Debug)
	 *
	 * T6_Overrides.level.json(実体ノードと子・参照ノード 2 つ・2 段のインライン subLevel)を LevelEditModel に読んでプレビューを作り、
	 * Flush してから: (1) 対応表の対象(トップレベルと 1 段目のインライン subLevel)のすべての実体ノードに、エンティティが 1 つずつある。
	 * (2) 参照ノードの部分木(ECS の親子をたどったもの)のエンティティがすべてその参照ノードの editId に引け、列の先頭が根で、数が一致する。
	 * (3) 列のすべてのエンティティが FindEditIdOfEntity で逆に引ける。(4) 2 段目の subLevel のノードは表に無い(1 段目まで)。
	 * (5) ReleasePreview で表が空になり、その後に同期の Load で生成しても表に入らない(観測が外れている)
	 */
	void RunPreviewEntityTableTest(TestResults& results)
	{
		const std::string name = "T16 (b) 対応表";
		const std::string path = std::string(TEST_DATA_DIR) + "/" + OVERRIDE_TEST_LEVEL;

		aq::level::LevelEditModel model;
		if (!model.LoadFile(path)) {
			Report(results, name, false, "読み込み失敗: " + path);
			return;
		}

		aq::ecs::EntityContext& ctx = aq::ecs::EntityContext::Get();
		model.RequestPreview();
		model.ProcessPreviewRequest();
		const bool beforeFlushEmpty = model.FindPreviewEntities(IdOf(model, "Inline")) == nullptr;   // 生成は次の Flush
		ctx.FlushPendingCommands();

		const LevelId previewId = model.GetPreviewLevelId();
		Report(results, name + " プレビューの生成", LevelManager::Get().IsSpawned(previewId) && beforeFlushEmpty,
			std::string("IsSpawned ") + (LevelManager::Get().IsSpawned(previewId) ? "true" : "false")
			+ " / Flush 前に空 " + (beforeFlushEmpty ? "true" : "false"));

		// (1) 実体ノード(トップレベルと 1 段目のインライン subLevel)
		{
			std::vector<const PrefabEditNode*> plainNodes;
			CollectPlainNodes(model.GetEntities(), plainNodes);
			for (const aq::level::SubLevelEdit& sub : model.GetSubLevels()) {
				if (sub.isInline) CollectPlainNodes(sub.entities, plainNodes);
			}
			std::string missing;
			for (const PrefabEditNode* node : plainNodes) {
				const std::vector<aq::ecs::EntityHandle>* entities = model.FindPreviewEntities(node->editId);
				if (entities == nullptr || entities->size() != 1) missing += (missing.empty() ? "" : ", ") + node->name;
			}
			// T6_Overrides は Inline・InlineChild・Inner1Node の 3 つ
			const bool passed = plainNodes.size() == 3 && missing.empty();
			Report(results, name + " 実体ノード", passed, passed ? std::string()
				: "実体ノード " + std::to_string(plainNodes.size()) + " / 期待 3 / エンティティが 1 つでない: " + missing);
		}

		// (2)(3) 参照ノード: 部分木のすべてがその editId に引け、先頭が根
		std::vector<aq::ecs::EntityHandle> releasedHandles;
		for (const char* refName : { VALUE_REF_FULL_NAME, VALUE_REF_PLAIN_NAME }) {
			const uint32_t refId = IdOf(model, refName);
			const std::vector<aq::ecs::EntityHandle>* entities = model.FindPreviewEntities(refId);
			if (refId == 0 || entities == nullptr || entities->empty()) {
				Report(results, name + " 参照ノード " + refName, false, "エンティティの列が無い");
				continue;
			}
			std::vector<aq::ecs::EntityHandle> subtree;
			const aq::ecs::EntityHandle root = entities->front();
			CollectEntitySubtree(root, subtree);

			bool allMapped = true;
			for (const aq::ecs::EntityHandle handle : subtree) {
				if (model.FindEditIdOfEntity(handle) != refId) allMapped = false;
			}
			bool allReverse = true;
			for (const aq::ecs::EntityHandle handle : *entities) {
				if (model.FindEditIdOfEntity(handle) != refId) allReverse = false;
				releasedHandles.push_back(handle);
			}
			const bool rootIsTop = !ctx.GetParent(root).IsValid();
			// 展開後はどちらも根 + 子 2 つ(RefFull: ChildA・ChildNew、RefPlain: ChildA・ChildB)
			const bool passed = allMapped && allReverse && rootIsTop && subtree.size() == entities->size() && entities->size() == 3;
			Report(results, name + " 参照ノード " + refName, passed, passed ? std::string()
				: "列 " + std::to_string(entities->size()) + " / 部分木 " + std::to_string(subtree.size()) + " / 期待 3"
				  + " / 部分木がすべて引ける " + (allMapped ? "true" : "false") + " / 列が逆に引ける " + (allReverse ? "true" : "false")
				  + " / 先頭が根 " + (rootIsTop ? "true" : "false"));
		}

		// (3) 実体ノードの逆引き
		{
			bool allReverse = true;
			for (const char* plainName : { "Inline", "InlineChild", "Inner1Node" }) {
				const uint32_t id = IdOf(model, plainName);
				const std::vector<aq::ecs::EntityHandle>* entities = model.FindPreviewEntities(id);
				if (entities == nullptr) { allReverse = false; continue; }
				for (const aq::ecs::EntityHandle handle : *entities) {
					if (model.FindEditIdOfEntity(handle) != id) allReverse = false;
					releasedHandles.push_back(handle);
				}
			}
			const bool unknownIsZero = model.FindEditIdOfEntity(aq::ecs::EntityHandle()) == 0;
			Report(results, name + " FindEditIdOfEntity", allReverse && unknownIsZero,
				std::string("逆に引ける ") + (allReverse ? "true" : "false") + " / 無効なハンドルが 0 " + (unknownIsZero ? "true" : "false"));
		}

		// (3b) 参照ノードの子の道筋でエンティティを引ける(エディタ E12b の仮想の子のドラッグ中の反映)。
		// RefFull は基準の ChildA への patch・足した ChildNew・消した ChildB を持つ
		{
			const uint32_t refId   = IdOf(model, VALUE_REF_FULL_NAME);
			const std::vector<aq::ecs::EntityHandle>* entities = model.FindPreviewEntities(refId);
			const aq::ecs::EntityHandle root     = (entities != nullptr && !entities->empty()) ? entities->front() : aq::ecs::EntityHandle();
			const aq::ecs::EntityHandle rootByPath = model.FindPreviewChildEntity(refId, {});
			const aq::ecs::EntityHandle childA   = model.FindPreviewChildEntity(refId, { "ChildA" });
			const aq::ecs::EntityHandle childNew = model.FindPreviewChildEntity(refId, { "ChildNew" });
			const bool rootOk     = root.IsValid() && rootByPath == root;
			const bool childAOk   = childA.IsValid() && childA != root && ctx.GetParent(childA) == root && model.FindEditIdOfEntity(childA) == refId;
			const bool childNewOk = childNew.IsValid() && childNew != childA && ctx.GetParent(childNew) == root;
			const bool missingOk  = !model.FindPreviewChildEntity(refId, { "ChildB" }).IsValid()
				&& !model.FindPreviewChildEntity(refId, { "NoSuchChild" }).IsValid()
				&& !model.FindPreviewChildEntity(refId, { "ChildA", "NoSuchChild" }).IsValid()
				&& !model.FindPreviewChildEntity(IdOf(model, "Inline"), {}).IsValid()
				&& !model.FindPreviewChildEntity(0, {}).IsValid();
			const bool passed = rootOk && childAOk && childNewOk && missingOk;
			Report(results, name + " FindPreviewChildEntity", passed, passed ? std::string()
				: std::string("空の道筋が根 ") + (rootOk ? "true" : "false") + " / ChildA が根の子 " + (childAOk ? "true" : "false")
				  + " / ChildNew が根の子 " + (childNewOk ? "true" : "false") + " / 無い道筋・実体ノード・0 が無効 " + (missingOk ? "true" : "false"));
		}

		// (4) 2 段目の subLevel(Inner1 の中の Inner2)のノードは対象外。エンティティ自体は生成されている
		{
			uint32_t inner2Id = 0;
			const auto& subLevels = model.GetSubLevels();
			if (!subLevels.empty() && !subLevels[0].subLevels.empty() && !subLevels[0].subLevels[0].entities.empty()) {
				inner2Id = subLevels[0].subLevels[0].entities[0]->editId;
			}
			// トップ 1 + 1、参照 3 + 3、Inner1Node 1、Inner2Node 1
			const uint32_t entityCount = CountEntities();
			const bool passed = inner2Id != 0 && model.FindPreviewEntities(inner2Id) == nullptr && entityCount == 10;
			Report(results, name + " 2 段目の subLevel は対象外", passed, passed ? std::string()
				: "Inner2Node の ID " + std::to_string(inner2Id) + " / 表にある " + (model.FindPreviewEntities(inner2Id) ? "true" : "false")
				  + " / " + CountDetail("エンティティ数", entityCount, 10));
		}

		// (5) ReleasePreview で空になり、観測も外れる
		{
			model.ReleasePreview();
			bool empty = true;
			for (const char* nodeName : { "Inline", "InlineChild", VALUE_REF_FULL_NAME, VALUE_REF_PLAIN_NAME, "Inner1Node" }) {
				if (model.FindPreviewEntities(IdOf(model, nodeName)) != nullptr) empty = false;
			}
			for (const aq::ecs::EntityHandle handle : releasedHandles) {
				if (model.FindEditIdOfEntity(handle) != 0) empty = false;
			}
			if (model.FindPreviewChildEntity(IdOf(model, VALUE_REF_FULL_NAME), { "ChildA" }).IsValid()) empty = false;

			// 同じ内容を同期の Load で生成しても、表に入らない
			const std::string key = "<t16-b-after-release>";
			std::shared_ptr<const aq::level::LevelData> data = aq::level::LevelSerializer::FromJson(model.ToJson(), model.GetBaseDir().c_str());
			bool observerRemoved = false;
			if (data) {
				LevelRegistry::Get().Register(key, data);
				LevelManager::Get().Load(key);
				ctx.FlushPendingCommands();
				observerRemoved = model.FindPreviewEntities(IdOf(model, "Inline")) == nullptr;
			}
			const bool passed = empty && releasedHandles.size() == 9 && observerRemoved;
			Report(results, name + " ReleasePreview で空になる", passed, passed ? std::string()
				: std::string("空 ") + (empty ? "true" : "false") + " / 引けていたエンティティ " + std::to_string(releasedHandles.size())
				  + " / 期待 9 / 後の Load で入らない " + (observerRemoved ? "true" : "false"));

			ResetSpawnTestWorld();
			LevelRegistry::Get().Unregister(key);
		}
	}
#endif


#ifdef AQ_DEBUG_IMGUI
	/** T16 (c) の値の許容 */
	static constexpr float GIZMO_TOLERANCE = 1e-4f;


	/** T16 (c): 2 つのベクトルの各成分の差が許容の内か */
	bool GizmoNearlyEqual(const aq::math::Vector3& a, const aq::math::Vector3& b)
	{
		return std::fabs(a.x - b.x) <= GIZMO_TOLERANCE && std::fabs(a.y - b.y) <= GIZMO_TOLERANCE && std::fabs(a.z - b.z) <= GIZMO_TOLERANCE;
	}


	/** T16 (c): 同じ回転か(q と -q は同じ回転なので符号をそろえて、各成分の差が許容の内か) */
	bool GizmoNearlyEqual(const aq::math::Quaternion& a, const aq::math::Quaternion& b)
	{
		const float sign = (a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w) < 0.0f ? -1.0f : 1.0f;
		return std::fabs(a.x * sign - b.x) <= GIZMO_TOLERANCE && std::fabs(a.y * sign - b.y) <= GIZMO_TOLERANCE
		    && std::fabs(a.z * sign - b.z) <= GIZMO_TOLERANCE && std::fabs(a.w * sign - b.w) <= GIZMO_TOLERANCE;
	}


	bool GizmoNearlyEqual(const aq::ecs::Transform& a, const aq::ecs::Transform& b)
	{
		return GizmoNearlyEqual(a.position, b.position) && GizmoNearlyEqual(a.rotation, b.rotation) && GizmoNearlyEqual(a.scale, b.scale);
	}


	/** T16 (c): 位置・回転(軸と角度 [rad])・拡縮から Transform を作る */
	aq::ecs::Transform MakeGizmoTransform(const aq::math::Vector3& position, const aq::math::Vector3& axis, const float angle,
	                                      const aq::math::Vector3& scale)
	{
		aq::math::Vector3 normalizedAxis = axis;
		normalizedAxis.Normalize();
		aq::ecs::Transform transform;
		transform.position = position;
		transform.rotation.SetRotation(normalizedAxis, angle);
		transform.scale    = scale;
		return transform;
	}


	/** T16 (c): Transform を 1 行の文字列にする(失敗の説明用) */
	std::string GizmoTransformText(const aq::ecs::Transform& t)
	{
		char text[256];
		std::snprintf(text, sizeof(text), "pos(%.5f, %.5f, %.5f) rot(%.5f, %.5f, %.5f, %.5f) scale(%.5f, %.5f, %.5f)",
			t.position.x, t.position.y, t.position.z, t.rotation.x, t.rotation.y, t.rotation.z, t.rotation.w, t.scale.x, t.scale.y, t.scale.z);
		return text;
	}


	/** T16 (c) の親の例 1 件 */
	struct GizmoParentCase
	{
		const char*        name;
		bool               hasParent;
		aq::ecs::Transform parent;
	};


	/** T16 (c) で使う親の例(親なし・一様の拡縮・非一様の拡縮 2 つ。どれも回転と平行移動あり) */
	std::vector<GizmoParentCase> MakeGizmoParentCases()
	{
		using aq::math::Vector3;
		return {
			{ "親なし",               false, aq::ecs::Transform() },
			{ "一様の親",             true,  MakeGizmoTransform(Vector3(10.0f, -3.0f, 4.0f), Vector3(0.0f, 1.0f, 0.0f), 1.2f, Vector3(2.0f, 2.0f, 2.0f)) },
			{ "非一様の親 (2,1,1)",   true,  MakeGizmoTransform(Vector3(-5.0f, 2.0f, 1.0f), Vector3(1.0f, 0.0f, 1.0f), 0.9f, Vector3(2.0f, 1.0f, 1.0f)) },
			{ "非一様の親 (0.5,3,1.5)", true, MakeGizmoTransform(Vector3(0.5f, 7.0f, -2.0f), Vector3(0.3f, -1.0f, 0.4f), -2.0f, Vector3(0.5f, 3.0f, 1.5f)) },
		};
	}


	/**
	 * T16 (c) GizmoMath の往復(E11c。Debug)
	 *
	 * ローカル → ComposeWorld(UpdateWorld と同じ規則)でワールド → WorldToLocal でローカルが元に戻る。
	 * ギズモの経路(ワールド → ComposeMatrix → DecomposeMatrix → WorldToLocal)でも元に戻る。許容 1e-4
	 */
	void RunGizmoMathRoundTripTest(TestResults& results)
	{
		using aq::math::Vector3;
		const aq::ecs::Transform local = MakeGizmoTransform(Vector3(1.5f, -2.0f, 3.0f), Vector3(1.0f, 2.0f, 0.5f), 0.7f, Vector3(1.5f, 0.5f, 2.0f));

		for (const GizmoParentCase& c : MakeGizmoParentCases()) {
			const std::string name = std::string("T16 (c) GizmoMath の往復 ") + c.name;
			const aq::ecs::Transform* parent = c.hasParent ? &c.parent : nullptr;
			const aq::ecs::Transform  world  = editor::GizmoMath::ComposeWorld(local, parent);

			// ワールド → ローカル
			aq::ecs::Transform back;
			const bool converted = editor::GizmoMath::WorldToLocal(world, parent, back);
			const bool restored  = converted && GizmoNearlyEqual(back, local);
			ReportOnFailure(results, name + " ワールド → ローカル", restored,
				converted ? "期待 " + GizmoTransformText(local) + " / 実際 " + GizmoTransformText(back) : std::string("WorldToLocal が false"));

			// 行列を経る(ImGuizmo に渡して戻ってきた行列を分ける経路)
			aq::ecs::Transform decomposed;
			const bool split = editor::GizmoMath::DecomposeMatrix(editor::GizmoMath::ComposeMatrix(world), decomposed);
			const bool sameWorld = split && GizmoNearlyEqual(decomposed, world);
			ReportOnFailure(results, name + " 行列の組み立てと分解", sameWorld,
				split ? "期待 " + GizmoTransformText(world) + " / 実際 " + GizmoTransformText(decomposed) : std::string("DecomposeMatrix が false"));

			aq::ecs::Transform backFromMatrix;
			const bool convertedFromMatrix = split && editor::GizmoMath::WorldToLocal(decomposed, parent, backFromMatrix);
			const bool restoredFromMatrix  = convertedFromMatrix && GizmoNearlyEqual(backFromMatrix, local);
			ReportOnFailure(results, name + " 行列を経たローカル", restoredFromMatrix,
				"期待 " + GizmoTransformText(local) + " / 実際 " + GizmoTransformText(backFromMatrix));
		}
	}


	/**
	 * T16 (c) GizmoMath::ComposeWorld が HierarcicalTransformSystem::UpdateWorld と同じ値になる(E11c。Debug)。
	 * T16 (b) と同じ Engine + EntityContext の環境で、親と子のエンティティを作り、System の Update を 1 回だけ直接呼ぶ。
	 * 子のワールドが ComposeWorld と一致し、WorldToLocal で子のローカルに戻る
	 */
	void RunGizmoMathUpdateWorldTest(TestResults& results)
	{
		using aq::math::Vector3;
		aq::ecs::EntityContext& ctx = aq::ecs::EntityContext::Get();
		const aq::ecs::Transform local = MakeGizmoTransform(Vector3(1.5f, -2.0f, 3.0f), Vector3(1.0f, 2.0f, 0.5f), 0.7f, Vector3(1.5f, 0.5f, 2.0f));

		for (const GizmoParentCase& c : MakeGizmoParentCases()) {
			if (!c.hasParent) continue;
			const std::string name = std::string("T16 (c) UpdateWorld と同じ規則 ") + c.name;

			const aq::ecs::EntityHandle parent = ctx.CreateEntity<>().GetHandle();
			const aq::ecs::EntityHandle child  = ctx.CreateEntity<>().GetHandle();
			auto* parentTransform = ctx.GetComponent<aq::ecs::TransformComponent>(parent);
			auto* childTransform  = ctx.GetComponent<aq::ecs::TransformComponent>(child);
			auto* childHierarchy  = ctx.GetComponent<aq::ecs::HierarchicalTransformComponent>(child);
			if (!parentTransform || !childTransform || !childHierarchy || !childHierarchy->SetParent(child, parent)) {
				Report(results, name, false, "親子のエンティティを作れない");
				continue;
			}
			parentTransform->position = c.parent.position;
			parentTransform->rotation = c.parent.rotation;
			parentTransform->scale    = c.parent.scale;
			childTransform->position  = local.position;
			childTransform->rotation  = local.rotation;
			childTransform->scale     = local.scale;

			{
				aq::ecs::HierarcicalTransformSystem system;
				system.Update();
			}

			const aq::ecs::Transform engineWorld = ctx.GetComponent<aq::ecs::HierarchicalTransformComponent>(child)->transform;
			const aq::ecs::Transform gizmoWorld  = editor::GizmoMath::ComposeWorld(local, &c.parent);
			ReportOnFailure(results, name + " ワールド", GizmoNearlyEqual(engineWorld, gizmoWorld),
				"UpdateWorld " + GizmoTransformText(engineWorld) + " / ComposeWorld " + GizmoTransformText(gizmoWorld));

			aq::ecs::Transform back;
			const bool restored = editor::GizmoMath::WorldToLocal(engineWorld, &c.parent, back) && GizmoNearlyEqual(back, local);
			ReportOnFailure(results, name + " ローカルへ戻る", restored, "期待 " + GizmoTransformText(local) + " / 実際 " + GizmoTransformText(back));

			ctx.RequestDestroyEntity(child);
			ctx.RequestDestroyEntity(parent);
			ctx.FlushPendingCommands();
		}
	}


	/**
	 * T16 (c) CompositeCommand(E11c。Debug)
	 *
	 * (1) 実行・取り消し・やり直しで ToJson が戻る。(2) 途中の子(2 つ目。存在しないノードを指す SetField)が失敗したら、
	 * false を返し ToJson が実行前と同じ。(3) 取り消しの途中の子が失敗したら、false を返し ToJson が取り消し前と同じ
	 */
	void RunCompositeCommandTest(TestResults& results)
	{
		const std::string name = "T16 (c) CompositeCommand";
		static constexpr uint32_t MISSING_NODE_ID = 0xfffffff0u;

		// (1) 2 つのキーをまとめたもの
		{
			aq::level::LevelEditModel model;
			if (!LoadValueTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			const uint32_t id = IdOf(model, "InlineChild");   // Transform と Spawner を持つ実体ノード
			editor::CompositeCommand composite("Transform");
			composite.Add(std::make_unique<editor::SetFieldCommand>(id, "Transform", "position", aq::ecs::ToJson(aq::math::Vector3(1.0f, 2.0f, 3.0f))));
			composite.Add(std::make_unique<editor::SetFieldCommand>(id, "Transform", "scale", aq::ecs::ToJson(aq::math::Vector3(2.0f, 1.0f, 1.0f))));
			ReportOnFailure(results, name + " 名前", std::string(composite.GetName()) == "Transform", composite.GetName());
			CheckUndoRedo(results, name, model, composite);
		}

		// (2) 実行の途中の失敗: 1 つ目の成功を取り消して、実行前と同じになる
		{
			aq::level::LevelEditModel model;
			if (!LoadValueTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			const uint32_t  id     = IdOf(model, "InlineChild");
			const JsonValue before = model.ToJson();
			editor::CompositeCommand composite("Transform");
			composite.Add(std::make_unique<editor::SetFieldCommand>(id, "Transform", "position", aq::ecs::ToJson(aq::math::Vector3(4.0f, 5.0f, 6.0f))));
			composite.Add(std::make_unique<editor::SetFieldCommand>(MISSING_NODE_ID, "Transform", "position", aq::ecs::ToJson(aq::math::Vector3(7.0f, 8.0f, 9.0f))));
			composite.Add(std::make_unique<editor::SetFieldCommand>(id, "Transform", "scale", aq::ecs::ToJson(aq::math::Vector3(3.0f, 3.0f, 3.0f))));
			const bool executed = composite.Execute(model);
			const JsonValue after = model.ToJson();
			ReportOnFailure(results, name + " 実行の途中の失敗", !executed && JsonEqualsExact(before, after),
				executed ? "true を返した" : "実行前と違う: " + StringifyOneLine(after));
		}

		// (3) 取り消しの途中の失敗: 取り消した 3 つ目を実行し直して、取り消し前と同じになる
		{
			aq::level::LevelEditModel model;
			if (!LoadValueTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			const uint32_t id = IdOf(model, "InlineChild");
			editor::CompositeCommand composite("Transform");
			composite.Add(std::make_unique<editor::SetFieldCommand>(id, "Transform", "position", aq::ecs::ToJson(aq::math::Vector3(4.0f, 5.0f, 6.0f))));
			composite.Add(std::make_unique<HistoryTestCommand>(true, false));   // 取り消しだけが失敗する
			composite.Add(std::make_unique<editor::SetFieldCommand>(id, "Transform", "scale", aq::ecs::ToJson(aq::math::Vector3(3.0f, 3.0f, 3.0f))));
			const bool      executed     = composite.Execute(model);
			const JsonValue executedJson = model.ToJson();
			const bool      undone       = composite.Undo(model);
			const JsonValue after        = model.ToJson();
			ReportOnFailure(results, name + " 取り消しの途中の失敗", executed && !undone && JsonEqualsExact(executedJson, after),
				!executed ? "実行が false" : (undone ? "取り消しが true を返した" : "取り消し前と違う: " + StringifyOneLine(after)));
		}
	}


	/**
	 * T16 (c) Transform の無い実体ノードへの AddComponentCommand("Transform", JSON)(E11c。Debug)
	 *
	 * 実行・取り消し・やり直しで ToJson が戻り(取り消しで Transform が外れる)、足した値が JSON のとおり。
	 * インスペクターと同じ RemoveComponent(ignoreAddable = false)と RemoveComponentCommand では今までどおり Transform を外せない
	 */
	void RunAddTransformCommandTest(TestResults& results)
	{
		const std::string name = "T16 (c) Transform の追加";
		aq::level::LevelEditModel model;
		if (!LoadStructureTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }

		auto node  = std::make_unique<PrefabEditNode>();
		node->name = "NoTransform";
		const uint32_t id = model.InsertNode(aq::level::NodeParent{ 0, -1 }, STRUCTURE_APPEND, std::move(node));
		JsonValue probe;
		if (id == 0 || model.GetComponentField(id, "Transform", "position", probe)) {
			Report(results, name, false, "Transform の無いノードを置けない");
			return;
		}
		const JsonValue original = model.ToJson();

		aq::math::Quaternion rotation;
		rotation.SetRotation(aq::math::Vector3(0.0f, 1.0f, 0.0f), 0.5f);
		JsonValue json = JsonValue::MakeObject();
		json.Set("position", aq::ecs::ToJson(aq::math::Vector3(1.0f, 2.0f, 3.0f)));
		json.Set("rotation", aq::ecs::ToJson(rotation));
		json.Set("scale",    aq::ecs::ToJson(aq::math::Vector3(2.0f, 1.0f, 1.0f)));

		editor::AddComponentCommand command(id, "Transform", json);
		CheckUndoRedo(results, name, model, command);

		// やり直した後: 値が JSON のとおり
		{
			JsonValue position;
			JsonValue scale;
			const bool hasValues = model.GetComponentField(id, "Transform", "position", position)
			                    && model.GetComponentField(id, "Transform", "scale", scale);
			const bool valuesOk  = hasValues && JsonEqualsExact(position, json["position"]) && JsonEqualsExact(scale, json["scale"]);
			ReportOnFailure(results, name + " 値", valuesOk, hasValues ? "position " + StringifyOneLine(position) + " scale " + StringifyOneLine(scale)
			                                                           : std::string("Transform が無い"));
		}

		// インスペクターの経路では Transform を外せない(モデルは変わらない)
		{
			const JsonValue before = model.ToJson();
			const bool removedByModel = model.RemoveComponent(id, "Transform");
			editor::RemoveComponentCommand removeCommand(id, "Transform");
			const bool removedByCommand = removeCommand.Execute(model);
			ReportOnFailure(results, name + " インスペクターでは外せない", !removedByModel && !removedByCommand && JsonEqualsExact(before, model.ToJson()),
				"Transform が外れた / モデルが変わった");
		}

		// 取り消すと Transform が外れ、実行前と同じ
		{
			const bool undone = command.Undo(model);
			const bool absent = !model.GetComponentField(id, "Transform", "position", probe);
			ReportOnFailure(results, name + " 取り消しで外れる", undone && absent && JsonEqualsExact(original, model.ToJson()),
				!undone ? "取り消しが false" : (absent ? "実行前と違う" : "Transform が残っている"));
		}
	}


	/** T16 (c) ギズモ(E11c。Debug)。CompositeCommand と Transform の追加は画面も Engine も要らない */
	void RunGizmoTests(TestResults& results)
	{
		RunGizmoMathRoundTripTest(results);
		RunCompositeCommandTest(results);
		RunAddTransformCommandTest(results);
	}
#endif


	/**
	 * T16 シーンビュー(E11)
	 *
	 * (a)(E11a。全構成)は Math/Bounds.h の IntersectRayAABB と Camera の ScreenPointToRay / WorldToClip を試す(画面も Engine も作らない)。
	 * (b)(E11b。Debug)は LevelEditModel のノードとエンティティの対応表を試す。T8 と同じく画面無しで Engine(Create のみ)と
	 * EntityContext を作り(System は登録しない)、遅延生成は FlushPendingCommands で進める。後始末も T8 と同じ順。
	 * (c)(E11c。Debug)は GizmoMath の往復、CompositeCommand、Transform の無い実体ノードへの AddComponentCommand を試す。
	 * ComposeWorld と UpdateWorld の一致だけは (b) と同じ環境で HierarcicalTransformSystem の Update を直接 1 回呼んで確かめる
	 */
	void RunSceneViewTests(TestResults& results)
	{
		RunRayAABBTest(results);
		RunCameraRoundTripTest(results);

#ifdef AQ_DEBUG_IMGUI
		RunGizmoTests(results);

		{
			const bool engineCreatedHere = !aq::Engine::IsCreated();
			if (engineCreatedHere) aq::Engine::Create();
			aq::ecs::EntityContext::Initialize();

			RunPreviewEntityTableTest(results);
			RunGizmoMathUpdateWorldTest(results);

			ResetSpawnTestWorld();
			LevelRegistry::Get().Clear();
			aq::ecs::EntityContext::Finalize();
			if (engineCreatedHere) aq::Engine::Release();
		}
#else
		std::printf("        T16 (b) / (c): AQ_DEBUG_IMGUI が無い構成(Release)なので行わない(LevelEditModel が無い)\n");
#endif
	}


#ifdef AQ_DEBUG_IMGUI
	/** T17 (a) の試験用 Level(名前を変えた参照ノードと、登録されていない型を override に持つ参照ノード。T6 の往復の対象からは外す) */
	static constexpr const char* T17_OVERRIDE_LEVEL = "T17_Overrides.level.json";


	/** 試験の中の JSON の文字列を読む */
	JsonValue ParseJsonText(const char* text)
	{
		return aq::util::JsonParser::ParseString(text);
	}


	/** actual が expectedText の JSON と構造で等しいかを 1 件として出す(違えば、期待と実際を説明に出す) */
	void ReportJsonText(TestResults& results, const std::string& name, const bool returned, const JsonValue& actual, const char* expectedText)
	{
		const JsonValue expected = ParseJsonText(expectedText);
		const bool      same     = JsonEqualsExact(actual, expected);
		ReportOnFailure(results, name, returned && same,
			(returned ? std::string() : std::string("false を返した / ")) + "期待 " + StringifyOneLine(expected) + " / 実際 " + StringifyOneLine(actual));
	}


	/** 参照ノードの今の override(取れなければ Null) */
	JsonValue CurrentOverrides(const aq::level::LevelEditModel& model, const uint32_t id)
	{
		JsonValue overrides;
		if (!model.GetReferenceOverrides(id, overrides)) return JsonValue();
		return overrides;
	}


	/** 参照ノードの解決済みのコンポーネント(取れなければ Null) */
	JsonValue ResolvedComponentsOf(const aq::level::LevelEditModel& model, const uint32_t id)
	{
		JsonValue resolved;
		if (!model.ResolveReferenceComponents(id, resolved, nullptr)) return JsonValue();
		return resolved;
	}


	/** nodes 以下(子孫を含む)の参照ノードの ID と名前を集める */
	void CollectReferenceNodes(const std::vector<std::unique_ptr<PrefabEditNode>>& nodes, std::vector<std::pair<uint32_t, std::string>>& out)
	{
		for (const auto& node : nodes) {
			if (!node->prefabRef.empty()) out.emplace_back(node->editId, node->name);
			CollectReferenceNodes(node->children, out);
		}
	}


	/** T17 (a) の操作の後の解決結果を試すための、TestData の Level を読み込んだモデル(基準ディレクトリは TestData) */
	bool LoadOverrideTestModel(aq::level::LevelEditModel& model, const char* fileName)
	{
		return model.LoadFile(std::string(TEST_DATA_DIR) + "/" + fileName);
	}


	/** 1 つのキーを書き換える SetOverridesCommand(OverrideEdit::SetField) */
	std::unique_ptr<editor::SetOverridesCommand> MakeSetFieldOverride(const uint32_t id, const std::string& typeName, const std::string& key,
	                                                                  const JsonValue& value)
	{
		return std::make_unique<editor::SetOverridesCommand>(id, [typeName, key, value](JsonValue& overrides)
			{
				return editor::OverrideEdit::SetField(overrides, typeName, key, value);
			}, editor::SetOverridesCommand::NAME_SET_FIELD);
	}


	/** T17 (a) 印の判定: components のキー、addedComponents の型(すべてのキー)、見出しの印、removedComponents */
	void RunOverrideMarkTest(TestResults& results)
	{
		using editor::OverrideEdit;
		const std::string name = "T17 (a) 印の判定";
		const JsonValue   overrides = ParseJsonText(
			R"({"components":{"Spawner":{"interval":2}},"addedComponents":{"AudioSource":{"volume":0.5}},"removedComponents":["AudioListener"]})");

		ReportOnFailure(results, name + " components のキー",
			OverrideEdit::IsFieldOverridden(overrides, "Spawner", "interval") && !OverrideEdit::IsFieldOverridden(overrides, "Spawner", "maxCount"),
			"interval が印なし、または maxCount が印あり");
		ReportOnFailure(results, name + " addedComponents の型はすべてのキー",
			OverrideEdit::IsFieldOverridden(overrides, "AudioSource", "volume") && OverrideEdit::IsFieldOverridden(overrides, "AudioSource", "loop")
			&& OverrideEdit::IsInAddedComponents(overrides, "AudioSource") && !OverrideEdit::IsInAddedComponents(overrides, "Spawner"),
			"addedComponents の型のキーに印が付かない");
		ReportOnFailure(results, name + " override の無い型",
			!OverrideEdit::IsFieldOverridden(overrides, "Transform", "position") && !OverrideEdit::IsComponentOverridden(overrides, "Transform"),
			"Transform に印が付いた");
		ReportOnFailure(results, name + " 見出しの印",
			OverrideEdit::GetComponentMark(overrides, "Spawner", true) == OverrideEdit::ComponentMark::Overridden
			&& OverrideEdit::GetComponentMark(overrides, "AudioSource", false) == OverrideEdit::ComponentMark::Added
			&& OverrideEdit::GetComponentMark(overrides, "AudioSource", true) == OverrideEdit::ComponentMark::Overridden
			&& OverrideEdit::GetComponentMark(overrides, "Transform", true) == OverrideEdit::ComponentMark::None,
			"(overridden) / (added) / 印なしの判定が違う");

		const std::vector<std::string> keys    = OverrideEdit::GetOverriddenKeys(overrides, "Spawner");
		const std::vector<std::string> removed = OverrideEdit::GetRemovedComponents(overrides);
		ReportOnFailure(results, name + " キーと removedComponents の一覧",
			keys == std::vector<std::string>{ "interval" } && removed == std::vector<std::string>{ "AudioListener" }
			&& OverrideEdit::IsRemoved(overrides, "AudioListener") && !OverrideEdit::IsRemoved(overrides, "Spawner"),
			"一覧が違う");
	}


	/** T17 (a) 値の書き込み: components / addedComponents の書き分け、2 つのキーを 1 回で、消された型・空の fields は false */
	void RunOverrideSetFieldTest(TestResults& results)
	{
		using editor::OverrideEdit;
		const std::string name = "T17 (a) SetField";
		{
			JsonValue  overrides = ParseJsonText(R"({"name":"N","components":{"Spawner":{"interval":2}}})");
			const bool returned  = OverrideEdit::SetField(overrides, "Spawner", "maxCount", JsonValue(5.0));
			ReportJsonText(results, name + " components へ足す", returned, overrides,
				R"({"name":"N","components":{"Spawner":{"interval":2,"maxCount":5}}})");
		}
		{
			JsonValue  overrides = ParseJsonText(R"({"addedComponents":{"AudioSource":{"volume":0.5,"loop":true}}})");
			const bool returned  = OverrideEdit::SetField(overrides, "AudioSource", "volume", JsonValue(0.25));
			ReportJsonText(results, name + " addedComponents の型はそこへ書く", returned, overrides,
				R"({"addedComponents":{"AudioSource":{"volume":0.25,"loop":true}}})");
		}
		{
			JsonValue  overrides = JsonValue::MakeObject();
			const bool returned  = OverrideEdit::SetField(overrides, "Transform",
				ParseJsonText(R"({"position":[1,2,3],"scale":[2,2,2]})"));
			ReportJsonText(results, name + " 2 つのキーを 1 回で", returned, overrides,
				R"({"components":{"Transform":{"position":[1,2,3],"scale":[2,2,2]}}})");
		}
		{
			JsonValue  overrides = ParseJsonText(R"({"removedComponents":["Spawner"]})");
			const bool removedRejected = !OverrideEdit::SetField(overrides, "Spawner", "interval", JsonValue(1.0));
			const bool emptyRejected   = !OverrideEdit::SetField(overrides, "Transform", JsonValue::MakeObject());
			ReportJsonText(results, name + " 消された型・空の fields は false", removedRejected && emptyRejected, overrides,
				R"({"removedComponents":["Spawner"]})");
		}
	}


	/** T17 (a) 元に戻す: フィールド(最後のキーで型ごと・components ごと消える)、コンポーネント、Revert All(子の項目は残る) */
	void RunOverrideRevertTest(TestResults& results)
	{
		using editor::OverrideEdit;
		const std::string name = "T17 (a) Revert";

		// フィールド: 1 つずつ消し、最後のキーで型が、最後の型で components が消える
		{
			JsonValue overrides = ParseJsonText(
				R"({"name":"N","components":{"Spawner":{"interval":2,"maxCount":5},"Transform":{"scale":[2,2,2]}}})");
			bool returned = OverrideEdit::RevertField(overrides, "Spawner", "interval");
			ReportJsonText(results, name + " フィールド", returned, overrides,
				R"({"name":"N","components":{"Spawner":{"maxCount":5},"Transform":{"scale":[2,2,2]}}})");
			returned = OverrideEdit::RevertField(overrides, "Spawner", "maxCount");
			ReportJsonText(results, name + " フィールド(最後のキーで型ごと消える)", returned, overrides,
				R"({"name":"N","components":{"Transform":{"scale":[2,2,2]}}})");
			returned = OverrideEdit::RevertField(overrides, "Transform", "scale");
			ReportJsonText(results, name + " フィールド(最後の型で components ごと消える)", returned, overrides, R"({"name":"N"})");
			const bool missing = !OverrideEdit::RevertField(overrides, "Transform", "scale");
			ReportJsonText(results, name + " フィールド(無いキーは false)", missing, overrides, R"({"name":"N"})");
		}

		// addedComponents の型はフィールド単位では戻さない
		{
			JsonValue  overrides = ParseJsonText(R"({"addedComponents":{"AudioSource":{"volume":0.5}}})");
			const bool rejected  = !OverrideEdit::RevertField(overrides, "AudioSource", "volume");
			ReportJsonText(results, name + " addedComponents のフィールドは false", rejected, overrides,
				R"({"addedComponents":{"AudioSource":{"volume":0.5}}})");
		}

		// コンポーネント: components と addedComponents の両方から消える
		{
			JsonValue overrides = ParseJsonText(
				R"({"components":{"Spawner":{"interval":2}},"addedComponents":{"Spawner":{"interval":3},"AudioSource":{"volume":0.5}}})");
			const bool returned = OverrideEdit::RevertComponent(overrides, "Spawner");
			ReportJsonText(results, name + " コンポーネント", returned, overrides, R"({"addedComponents":{"AudioSource":{"volume":0.5}}})");
			const bool missing = !OverrideEdit::RevertComponent(overrides, "Spawner");
			ReportOnFailure(results, name + " コンポーネント(無い型は false)", missing, "true を返した");
		}

		// Revert All: name・children・removedChildren は残る
		{
			JsonValue overrides = ParseJsonText(R"({"name":"N","components":{"Spawner":{"interval":2}},
				"addedComponents":{"AudioSource":{"volume":0.5}},"removedComponents":["AudioListener"],
				"children":[{"name":"ChildA","components":{"Transform":{"position":[0,1,0]}}}],"removedChildren":["ChildB"]})");
			const bool returned = OverrideEdit::RevertAll(overrides);
			ReportJsonText(results, name + " Revert All(子の項目は残る)", returned, overrides,
				R"({"name":"N","children":[{"name":"ChildA","components":{"Transform":{"position":[0,1,0]}}}],"removedChildren":["ChildB"]})");
			const bool again = !OverrideEdit::RevertAll(overrides);
			ReportOnFailure(results, name + " Revert All(戻すものが無ければ false)", again, "true を返した");
		}
	}


	/** T17 (a) Add / Remove / Restore Component(基準にある型・無い型、removedComponents が空になったらキーごと消える) */
	void RunOverrideAddRemoveTest(TestResults& results)
	{
		using editor::OverrideEdit;
		const std::string name = "T17 (a) Add / Remove / Restore";
		const JsonValue   defaults = ParseJsonText(R"({"volume":1,"loop":false})");

		// Add: components に全フィールド。addedComponents に同じ型が残っていれば消す
		{
			JsonValue  overrides = ParseJsonText(R"({"addedComponents":{"AudioSource":{"volume":0.5}}})");
			const bool returned  = OverrideEdit::AddComponent(overrides, "AudioSource", defaults);
			ReportJsonText(results, name + " Add", returned, overrides, R"({"components":{"AudioSource":{"volume":1,"loop":false}}})");
		}
		// Add: removedComponents にある型は false(先に復元する)
		{
			JsonValue  overrides = ParseJsonText(R"({"removedComponents":["AudioSource"]})");
			const bool rejected  = !OverrideEdit::AddComponent(overrides, "AudioSource", defaults);
			ReportJsonText(results, name + " Add(消された型は false)", rejected, overrides, R"({"removedComponents":["AudioSource"]})");
		}
		// Remove(基準にある型): removedComponents に足し、components / addedComponents から消す
		{
			JsonValue overrides = ParseJsonText(
				R"({"components":{"Spawner":{"interval":2}},"addedComponents":{"Spawner":{"interval":3}},"removedComponents":["AudioListener"]})");
			const bool returned = OverrideEdit::RemoveComponent(overrides, "Spawner", true);
			ReportJsonText(results, name + " Remove(基準にある型)", returned, overrides, R"({"removedComponents":["AudioListener","Spawner"]})");
			const bool again = !OverrideEdit::RemoveComponent(overrides, "Spawner", true);
			ReportOnFailure(results, name + " Remove(消し済みは false)", again, "true を返した");
		}
		// Remove(足した型): override から消すだけ
		{
			JsonValue  overrides = ParseJsonText(R"({"name":"N","components":{"AudioSource":{"volume":1,"loop":false}}})");
			const bool returned  = OverrideEdit::RemoveComponent(overrides, "AudioSource", false);
			ReportJsonText(results, name + " Remove(足した型)", returned, overrides, R"({"name":"N"})");
			const bool missing = !OverrideEdit::RemoveComponent(overrides, "AudioSource", false);
			ReportOnFailure(results, name + " Remove(足した型が無ければ false)", missing, "true を返した");
		}
		// Restore: 外し、空になったらキーごと消える
		{
			JsonValue overrides = ParseJsonText(R"({"name":"N","removedComponents":["AudioListener","Spawner"]})");
			bool returned = OverrideEdit::RestoreComponent(overrides, "Spawner");
			ReportJsonText(results, name + " Restore", returned, overrides, R"({"name":"N","removedComponents":["AudioListener"]})");
			returned = OverrideEdit::RestoreComponent(overrides, "AudioListener");
			ReportJsonText(results, name + " Restore(空になったらキーごと消える)", returned, overrides, R"({"name":"N"})");
			const bool missing = !OverrideEdit::RestoreComponent(overrides, "AudioListener");
			ReportOnFailure(results, name + " Restore(無い型は false)", missing, "true を返した");
		}
	}


	/** モデルのすべての参照ノードで GetReferenceOverrides → SetReferenceOverrides を行い、ToJson が変わらないかを 1 件ずつ出す */
	void CheckOverridesRoundTrip(TestResults& results, const std::string& label, aq::level::LevelEditModel& model)
	{
		std::vector<std::pair<uint32_t, std::string>> references;
		CollectReferenceNodes(model.GetEntities(), references);
		for (const aq::level::SubLevelEdit& sub : model.GetSubLevels()) {
			if (sub.isInline) CollectReferenceNodes(sub.entities, references);
		}
		if (references.empty()) {
			Report(results, "T17 (a) Get → Set の往復 " + label, false, "参照ノードが無い");
			return;
		}

		for (const auto& [id, nodeName] : references) {
			const std::string name   = "T17 (a) Get → Set の往復 " + label + " " + nodeName;
			const JsonValue   before = model.ToJson();
			JsonValue         overrides;
			const bool        got    = model.GetReferenceOverrides(id, overrides);
			const bool        set    = got && model.SetReferenceOverrides(id, overrides);
			const JsonValue   after  = model.ToJson();
			const bool        same   = JsonEqualsExact(before, after);
			ReportOnFailure(results, name, set && same,
				!got ? "Get が false" : (!set ? "Set が false" : "ToJson が変わった: " + StringifyOneLine(after)));
		}
	}


	/**
	 * T17 (a) GetReferenceOverrides → SetReferenceOverrides の往復(T6 の試験データのすべての参照ノードと、T17 の試験データ)。
	 * Set は editId・name・prefabRef を変えない。参照ノードでない・オブジェクトでない override は false でモデルを変えない
	 */
	void RunOverrideRoundTripTest(TestResults& results)
	{
		const std::string name = "T17 (a) Get / Set";

		// T6_Overrides(RefFull・RefPlain)と T17_Overrides(名前を変えた参照ノード・登録されていない型)
		for (const char* fileName : { OVERRIDE_TEST_LEVEL, T17_OVERRIDE_LEVEL }) {
			aq::level::LevelEditModel model;
			if (!LoadOverrideTestModel(model, fileName)) {
				Report(results, name + " " + fileName, false, "試験用 Level を読み込めない");
				continue;
			}
			CheckOverridesRoundTrip(results, fileName, model);
		}

		// T6_Nested(実体の根の子にある入れ子の参照ノード NestedRef。子の override を持つ)を Level のエンティティとして読む
		{
			const JsonValue nested = aq::util::JsonParser::ParseFile((std::string(TEST_DATA_DIR) + "/T6_Nested.prefab.json").c_str());
			JsonValue       entities = JsonValue::MakeArray();
			entities.PushBack(nested);
			JsonValue level = JsonValue::MakeObject();
			level.Set("name", JsonValue(std::string("T17_Nested")));
			level.Set("entities", std::move(entities));
			aq::level::LevelEditModel model;
			if (!nested.IsObject() || !model.FromJson(level)) {
				Report(results, name + " T6_Nested.prefab.json", false, "試験用 Prefab を読み込めない");
			} else {
				CheckOverridesRoundTrip(results, "T6_Nested.prefab.json", model);
			}
		}

		aq::level::LevelEditModel model;
		if (!LoadOverrideTestModel(model, T17_OVERRIDE_LEVEL)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }

		// overrides.name が違う JSON を Set しても、ノードの名前・ID・参照先は変わらない(書き出しの overrides.name はノードの名前)
		{
			const uint32_t             id     = IdOf(model, "RenamedOverride");
			const PrefabEditNode*      node   = model.FindNode(id);
			const std::string          prefab = node ? node->prefabRef : std::string();
			JsonValue                  overrides = CurrentOverrides(model, id);
			overrides.Set("name", JsonValue(std::string("Other")));
			const bool                 set    = model.SetReferenceOverrides(id, overrides);
			const PrefabEditNode*      after  = model.FindNode(id);
			const JsonValue            json   = after ? aq::ecs::PrefabNodeToJson(*after) : JsonValue();
			const bool kept = set && after == node && after != nullptr && after->name == "RenamedOverride" && after->editId == id
				&& after->prefabRef == prefab && json["name"].AsString() == "RenamedOverride"
				&& json["overrides"]["name"].AsString() == "RenamedOverride";
			ReportOnFailure(results, name + " Set は名前・ID・参照先を変えない", kept, "書き出し: " + StringifyOneLine(json));
		}

		// 参照ノードでない・無い ID・オブジェクトでない override は false で、モデルは変えない
		{
			aq::level::LevelEditModel value;
			if (!LoadValueTestModel(value)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			const JsonValue before   = value.ToJson();
			JsonValue       out;
			const bool rejected = !value.GetReferenceOverrides(IdOf(value, "Inline"), out)
				&& !value.SetReferenceOverrides(IdOf(value, "Inline"), JsonValue::MakeObject())
				&& !value.GetReferenceOverrides(99999, out)
				&& !value.SetReferenceOverrides(99999, JsonValue::MakeObject())
				&& !value.SetReferenceOverrides(IdOf(value, VALUE_REF_PLAIN_NAME), JsonValue(1.0));
			ReportOnFailure(results, name + " 失敗する Get / Set", rejected && JsonEqualsExact(before, value.ToJson()),
				rejected ? "モデルが変わった" : "true を返した");
		}
	}


	/** T17 (a) ResolveReferenceBase: この参照ノードの override を当てない値(参照先の根と子)を返す。参照ノードでなければ false */
	void RunOverrideBaseTest(TestResults& results)
	{
		const std::string name = "T17 (a) ResolveReferenceBase";
		aq::level::LevelEditModel model;
		if (!LoadValueTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }

		JsonValue   base;
		std::string error;
		const bool  ok = model.ResolveReferenceBase(IdOf(model, VALUE_REF_FULL_NAME), base, &error);
		const JsonValue& components = base["components"];
		const JsonValue& children   = base["children"];
		const bool values = ok && components["Spawner"]["interval"].AsDouble() == 1.0
			&& components["Transform"]["position"][0].AsDouble() == 0.0
			&& components.Contains("AudioListener") && !components.Contains("AudioSource")
			&& children.Size() == 2 && children[0]["name"].AsString() == "ChildA" && children[1]["name"].AsString() == "ChildB"
			&& children[0]["components"]["Transform"]["position"][1].AsDouble() == 0.5;
		ReportOnFailure(results, name + " override を当てない値", values, ok ? "基準: " + StringifyOneLine(base) : error);

		JsonValue  none;
		const bool notRef = !model.ResolveReferenceBase(IdOf(model, "Inline"), none, &error) && !error.empty();
		ReportOnFailure(results, name + " 参照ノードでない", notRef, "true を返した、または error が空");
	}


	/** T17 (a) SetOverridesCommand の実行・取り消し・やり直しと、変換が false のとき */
	void RunOverrideCommandTest(TestResults& results)
	{
		const std::string name = "T17 (a) SetOverridesCommand";

		// override に無いキー・override にあるキー・addedComponents の型・Remove・Restore
		struct CommandCase
		{
			const char* label;
			const char* nodeName;
			std::function<bool(JsonValue&)> transform;
		};
		const CommandCase cases[] = {
			{ "override に無いキー", VALUE_REF_PLAIN_NAME, [](JsonValue& o) { return editor::OverrideEdit::SetField(o, "Spawner", "interval", JsonValue(7.0)); } },
			{ "override にあるキー", VALUE_REF_FULL_NAME,  [](JsonValue& o) { return editor::OverrideEdit::SetField(o, "Spawner", "interval", JsonValue(9.0)); } },
			{ "Revert",              VALUE_REF_FULL_NAME,  [](JsonValue& o) { return editor::OverrideEdit::RevertComponent(o, "Transform"); } },
			{ "Remove",              VALUE_REF_PLAIN_NAME, [](JsonValue& o) { return editor::OverrideEdit::RemoveComponent(o, "Spawner", true); } },
			{ "Restore",             VALUE_REF_FULL_NAME,  [](JsonValue& o) { return editor::OverrideEdit::RestoreComponent(o, "AudioListener"); } },
		};
		for (const CommandCase& c : cases) {
			aq::level::LevelEditModel model;
			if (!LoadValueTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			editor::SetOverridesCommand command(IdOf(model, c.nodeName), c.transform, editor::SetOverridesCommand::NAME_SET_FIELD);
			CheckUndoRedo(results, name + " " + c.label, model, command);
		}

		// 変換が false・参照ノードでない: false で、モデルは変えない
		{
			aq::level::LevelEditModel model;
			if (!LoadValueTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			const JsonValue before = model.ToJson();
			editor::SetOverridesCommand noTarget(IdOf(model, VALUE_REF_PLAIN_NAME), [](JsonValue& o)
				{
					return editor::OverrideEdit::RevertComponent(o, "Spawner");   // RefPlain に override は無い
				}, editor::SetOverridesCommand::NAME_REVERT_OVERRIDE);
			editor::SetOverridesCommand notReference(IdOf(model, "Inline"), [](JsonValue& o)
				{
					return editor::OverrideEdit::SetField(o, "Transform", "scale", ParseJsonText("[2,2,2]"));
				}, editor::SetOverridesCommand::NAME_SET_FIELD);
			const bool rejected = !noTarget.Execute(model) && !notReference.Execute(model);
			ReportOnFailure(results, name + " 失敗する変換・参照ノードでない", rejected && JsonEqualsExact(before, model.ToJson()),
				rejected ? "モデルが変わった" : "true を返した");
			ReportOnFailure(results, name + " 名前", std::string(noTarget.GetName()) == "Revert Override", noTarget.GetName());
		}
	}


	/**
	 * T17 (a) 混ぜた操作の Undo: RefPlain で Spawner.interval を変える → Revert → Revert を Undo → 変更を Undo で、ToJson が最初と同じ。
	 * 同じフレームに積んだ 2 つ(別の型のフィールドの変更と Remove Component)は、両方が残る
	 */
	void RunOverrideMixedUndoTest(TestResults& results)
	{
		const std::string name = "T17 (a) 混ぜた操作の Undo";
		{
			aq::level::LevelEditModel model;
			if (!LoadValueTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			const uint32_t  id       = IdOf(model, VALUE_REF_PLAIN_NAME);
			const JsonValue original = model.ToJson();

			const auto change = MakeSetFieldOverride(id, "Spawner", "interval", JsonValue(7.0));
			editor::SetOverridesCommand revert(id, [](JsonValue& o)
				{
					return editor::OverrideEdit::RevertField(o, "Spawner", "interval");
				}, editor::SetOverridesCommand::NAME_REVERT_OVERRIDE);

			const bool changed  = change->Execute(model) && CurrentOverrides(model, id)["components"]["Spawner"]["interval"].AsDouble() == 7.0;
			const bool reverted = revert.Execute(model) && JsonEqualsExact(original, model.ToJson());
			const bool undoneRevert = revert.Undo(model) && ResolvedComponentsOf(model, id)["Spawner"]["interval"].AsDouble() == 7.0;
			const bool undoneChange = change->Undo(model);
			const JsonValue after   = model.ToJson();
			ReportOnFailure(results, name + " 変更 → Revert → Undo → Undo", changed && reverted && undoneRevert && undoneChange && JsonEqualsExact(original, after),
				std::string("changed=") + (changed ? "1" : "0") + " reverted=" + (reverted ? "1" : "0") + " undoneRevert=" + (undoneRevert ? "1" : "0")
				+ " / 最後: " + StringifyOneLine(after));
		}

		// 同じフレームに 2 つ積む(2 つとも作ってから順に実行する。EditorContext::ApplyCommands と同じ)
		{
			aq::level::LevelEditModel model;
			if (!LoadValueTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			const uint32_t  id       = IdOf(model, VALUE_REF_PLAIN_NAME);
			const JsonValue original = model.ToJson();

			const auto move = MakeSetFieldOverride(id, "Transform", "position", ParseJsonText("[1,2,3]"));
			editor::SetOverridesCommand remove(id, [](JsonValue& o)
				{
					return editor::OverrideEdit::RemoveComponent(o, "Spawner", true);
				}, editor::SetOverridesCommand::NAME_REMOVE_COMPONENT);
			const bool executed = move->Execute(model) && remove.Execute(model);
			ReportJsonText(results, name + " 同じフレームの 2 つが両方残る", executed, CurrentOverrides(model, id),
				R"({"components":{"Transform":{"position":[1,2,3]}},"removedComponents":["Spawner"]})");

			const JsonValue resolved = ResolvedComponentsOf(model, id);
			ReportOnFailure(results, name + " 同じフレームの 2 つの解決結果",
				!resolved.Contains("Spawner") && resolved["Transform"]["position"][2].AsDouble() == 3.0, StringifyOneLine(resolved));

			const bool undone = remove.Undo(model) && move->Undo(model);
			ReportOnFailure(results, name + " 同じフレームの 2 つの取り消し", undone && JsonEqualsExact(original, model.ToJson()),
				"元と違う: " + StringifyOneLine(model.ToJson()));
		}
	}


	/**
	 * T17 (a) 各操作の後の解決結果: addedComponents の型のフィールドの変更、Revert で基準の値、Remove で型が消える、Restore で戻る、
	 * Add で足した型が出て、その Revert で消える、Revert All で基準と同じ
	 */
	void RunOverrideResolveTest(TestResults& results)
	{
		const std::string name = "T17 (a) 操作の後の解決結果";

		// addedComponents の型(RefFull の AudioSource)のフィールドの変更は addedComponents に書かれ、解決結果に出る
		{
			aq::level::LevelEditModel model;
			if (!LoadValueTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			const uint32_t id = IdOf(model, VALUE_REF_FULL_NAME);
			const bool executed = MakeSetFieldOverride(id, "AudioSource", "volume", JsonValue(0.25))->Execute(model);
			const JsonValue overrides = CurrentOverrides(model, id);
			const JsonValue resolved  = ResolvedComponentsOf(model, id);
			const bool written = executed && overrides["addedComponents"]["AudioSource"]["volume"].AsDouble() == 0.25
				&& overrides["addedComponents"]["AudioSource"]["loop"].AsBool() && !overrides["components"].Contains("AudioSource")
				&& resolved["AudioSource"]["volume"].AsDouble() == 0.25;
			ReportOnFailure(results, name + " addedComponents の型のフィールド", written,
				"override: " + StringifyOneLine(overrides) + " / 解決: " + StringifyOneLine(resolved));
		}

		// Revert で基準の値(Prefab の Spawner.interval は 1)に戻る
		{
			aq::level::LevelEditModel model;
			if (!LoadValueTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			const uint32_t id = IdOf(model, VALUE_REF_FULL_NAME);
			editor::SetOverridesCommand revert(id, [](JsonValue& o)
				{
					return editor::OverrideEdit::RevertField(o, "Spawner", "interval");
				}, editor::SetOverridesCommand::NAME_REVERT_OVERRIDE);
			const bool      executed = revert.Execute(model);
			const JsonValue resolved = ResolvedComponentsOf(model, id);
			ReportOnFailure(results, name + " Revert で基準の値", executed && resolved["Spawner"]["interval"].AsDouble() == 1.0
				&& !CurrentOverrides(model, id)["components"].Contains("Spawner"), StringifyOneLine(resolved));
		}

		// Remove で型が消え、Restore で戻る(RefFull の AudioListener は読み込んだときから removedComponents にある)
		{
			aq::level::LevelEditModel model;
			if (!LoadValueTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			const uint32_t id = IdOf(model, VALUE_REF_PLAIN_NAME);
			editor::SetOverridesCommand remove(id, [](JsonValue& o)
				{
					return editor::OverrideEdit::RemoveComponent(o, "AudioListener", true);
				}, editor::SetOverridesCommand::NAME_REMOVE_COMPONENT);
			const bool removed = remove.Execute(model) && !ResolvedComponentsOf(model, id).Contains("AudioListener");
			ReportOnFailure(results, name + " Remove で型が消える", removed, StringifyOneLine(ResolvedComponentsOf(model, id)));

			const uint32_t fullId = IdOf(model, VALUE_REF_FULL_NAME);
			editor::SetOverridesCommand restore(fullId, [](JsonValue& o)
				{
					return editor::OverrideEdit::RestoreComponent(o, "AudioListener");
				}, editor::SetOverridesCommand::NAME_RESTORE_COMPONENT);
			const bool restored = restore.Execute(model) && ResolvedComponentsOf(model, fullId).Contains("AudioListener")
				&& !CurrentOverrides(model, fullId).Contains("removedComponents");
			ReportOnFailure(results, name + " Restore で戻る", restored, StringifyOneLine(CurrentOverrides(model, fullId)));
		}

		// Add で足した型(基準に無い AudioSource)が出て、そのコンポーネントの Revert で消える
		{
			aq::level::LevelEditModel model;
			if (!LoadValueTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			const uint32_t            id       = IdOf(model, VALUE_REF_PLAIN_NAME);
			const ComponentRegistry&  registry = ComponentRegistry::Get();
			const ComponentMeta*      meta     = registry.Find("AudioSource");
			JsonValue                 defaults;
			if (meta && meta->serializePtr) {
				AlignedStorage storage(registry.TypeOf("AudioSource"));
				meta->serializePtr(storage.Get(), defaults);
			}
			editor::SetOverridesCommand add(id, [defaults](JsonValue& o)
				{
					return editor::OverrideEdit::AddComponent(o, "AudioSource", defaults);
				}, editor::SetOverridesCommand::NAME_ADD_COMPONENT);
			const bool added = defaults.IsObject() && add.Execute(model) && ResolvedComponentsOf(model, id).Contains("AudioSource")
				&& JsonEqualsExact(CurrentOverrides(model, id)["components"]["AudioSource"], defaults);
			ReportOnFailure(results, name + " Add で足した型が出る", added, StringifyOneLine(CurrentOverrides(model, id)));

			editor::SetOverridesCommand revert(id, [](JsonValue& o)
				{
					return editor::OverrideEdit::RevertComponent(o, "AudioSource");
				}, editor::SetOverridesCommand::NAME_REVERT_OVERRIDE);
			const bool reverted = revert.Execute(model) && !ResolvedComponentsOf(model, id).Contains("AudioSource");
			ReportOnFailure(results, name + " 足した型の Revert で消える", reverted, StringifyOneLine(ResolvedComponentsOf(model, id)));
		}

		// Revert All で、解決結果のコンポーネントが基準と同じになる(子の override は残る)
		{
			aq::level::LevelEditModel model;
			if (!LoadValueTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			const uint32_t id = IdOf(model, VALUE_REF_FULL_NAME);
			editor::SetOverridesCommand revertAll(id, [](JsonValue& o)
				{
					return editor::OverrideEdit::RevertAll(o);
				}, editor::SetOverridesCommand::NAME_REVERT_OVERRIDE);
			JsonValue base;
			const bool executed = revertAll.Execute(model) && model.ResolveReferenceBase(id, base, nullptr);
			const JsonValue resolved  = ResolvedComponentsOf(model, id);
			const JsonValue overrides = CurrentOverrides(model, id);
			ReportOnFailure(results, name + " Revert All で基準と同じ", executed && JsonEqualsExact(resolved, base["components"])
				&& overrides.Contains("children") && overrides.Contains("removedChildren") && overrides.Contains("name"),
				"override: " + StringifyOneLine(overrides) + " / 解決: " + StringifyOneLine(resolved));
		}
	}


	/** T17 (a) 登録済みの型の Reflect の永続キー(トップレベル)に、入れ子のオブジェクトが無い(印はトップレベルのキー単位で付けるため) */
	void RunOverrideNestedKeyTest(TestResults& results)
	{
		const ComponentRegistry& registry = ComponentRegistry::Get();
		std::string nestedKeys;
		for (const auto& [type, meta] : registry.GetAll()) {
			if (!meta.serializePtr) continue;
			AlignedStorage storage(type);
			JsonValue      json;
			meta.serializePtr(storage.Get(), json);
			for (const auto& [key, value] : json.GetObject()) {
				if (value.IsObject()) nestedKeys += std::string(" ") + NameOf(meta) + "." + key;
			}
		}
		ReportOnFailure(results, "T17 (a) 永続キーに入れ子のオブジェクトが無い", nestedKeys.empty(), "入れ子のキー:" + nestedKeys);
	}


	/** 編集イベントの列を「段階 キー」の並びにする(2 つの列が同じかを比べる) */
	std::string EventOutline(const std::vector<FieldEditEvent>& events)
	{
		std::string out;
		for (const FieldEditEvent& event : events) {
			out += std::string(PhaseName(event.phase)) + " " + event.key + ";";
		}
		return out;
	}


	/**
	 * T17 (a) drawEditPtr の矩形の出力: T4 / T5 と同じ画面無しの ImGui で Transform の drawEditPtr を呼ぶ。
	 * outRects を渡すと永続キーごとに 1 つずつ矩形が末尾に足され(前からある要素は残る)、nullptr なら何も記録しない。
	 * イベントは両方で同じ
	 */
	void RunDrawEditRectsTest(TestResults& results)
	{
		const std::string        name     = "T17 (a) drawEditPtr の矩形の出力";
		const ComponentRegistry& registry = ComponentRegistry::Get();
		const ComponentMeta*     meta     = registry.Find("Transform");
		if (meta == nullptr || !meta->drawEditPtr || !meta->serializePtr) {
			Report(results, name, false, "Transform の drawEditPtr / serializePtr が無い");
			return;
		}

		// HeadlessImGui は作るとそのコンテキストを今のコンテキストにする。試験用の型は描かず、ウィンドウの中で drawEditPtr を呼ぶ
		HeadlessImGui  gui;
		AlignedStorage storage(registry.TypeOf("Transform"));
		JsonValue      json;
		meta->serializePtr(storage.Get(), json);

		const auto drawFrame = [&](std::vector<FieldEditEvent>& events, std::vector<FieldItemRect>* outRects)
			{
				ImGui::NewFrame();
				ImGui::SetNextWindowPos(ImVec2(0.0f, 0.0f));
				ImGui::SetNextWindowSize(ImVec2(DISPLAY_WIDTH, DISPLAY_HEIGHT));
				ImGui::Begin("ReflectionTestT17", nullptr,
					ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings);
				meta->drawEditPtr(storage.Get(), events, outRects);
				ImGui::End();
				ImGui::Render();
			};

		// 矩形を受け取る(前からある要素の後ろに足されること)
		std::vector<FieldEditEvent> eventsWithRects;
		std::vector<FieldItemRect>  rects;
		rects.push_back(FieldItemRect{ "sentinel", ImVec2(0.0f, 0.0f), ImVec2(0.0f, 0.0f) });
		drawFrame(eventsWithRects, &rects);

		std::string detail;
		bool        passed = !rects.empty() && rects.front().key == "sentinel" && rects.size() == 1 + json.GetObject().size();
		for (const auto& [key, value] : json.GetObject()) {
			const size_t count = static_cast<size_t>(std::count_if(rects.begin() + 1, rects.end(), [&key](const FieldItemRect& rect)
				{
					return rect.key == key;
				}));
			if (count != 1) {
				passed  = false;
				detail += " " + key + "=" + std::to_string(count);
			}
		}
		for (size_t i = 1; i < rects.size(); ++i) {
			if (!(rects[i].max.x > rects[i].min.x && rects[i].max.y > rects[i].min.y)) {
				passed  = false;
				detail += " " + rects[i].key + " の矩形が空";
			}
		}
		ReportOnFailure(results, name + " 永続キーごとに 1 つ", passed,
			"矩形の数 " + std::to_string(rects.size()) + "(先頭の 1 つは前からある要素)/ キーの数 " + std::to_string(json.GetObject().size()) + detail);

		// 受け取らない(nullptr): 落ちずに描け、イベントは受け取ったときと同じ
		std::vector<FieldEditEvent> eventsWithoutRects;
		drawFrame(eventsWithoutRects, nullptr);
		const std::string with    = EventOutline(eventsWithRects);
		const std::string without = EventOutline(eventsWithoutRects);
		ReportOnFailure(results, name + " nullptr でもイベントは同じ", with == without, "受け取る: " + with + " / nullptr: " + without);
	}


	/** T17 (b) の試験用 Level(参照ノード TreeRef が T17_Tree.prefab.json を指す。T6 の往復の対象からは外す) */
	static constexpr const char* T17_CHILDREN_LEVEL = "T17_Children.level.json";
	static constexpr const char* T17_TREE_REF_NAME  = "TreeRef";

	/** T17 (b) の試験用 Level を読んだときの、TreeRef の解決結果の木の並び */
	static constexpr const char* T17_TREE_OUTLINE =
		"TreeRef(Arm(Hand),Twin,Twin,AddedInline(AddedGrand),AddedRefRenamed(ChildA,ChildB),AddedOwn)";


	/** 解決結果の木の名前の並び("名前(子,子(孫))" の形。子は解決結果の順) */
	std::string TreeOutline(const JsonValue& node)
	{
		std::string out = node["name"].IsString() ? node["name"].AsString() : std::string("?");
		const JsonValue& children = node["children"];
		if (children.Size() == 0) return out;
		out += "(";
		for (size_t i = 0; i < children.Size(); ++i) {
			if (i > 0) out += ",";
			out += TreeOutline(children[i]);
		}
		return out + ")";
	}


	/** 参照ノードの解決結果の木(取れなければ Null) */
	JsonValue ResolvedTreeOf(const aq::level::LevelEditModel& model, const uint32_t id)
	{
		JsonValue tree;
		if (!model.ResolveReferenceTree(id, tree, nullptr)) return JsonValue();
		return tree;
	}


	/** 参照ノードの基準の木(取れなければ Null) */
	JsonValue BaseTreeOf(const aq::level::LevelEditModel& model, const uint32_t id)
	{
		JsonValue tree;
		if (!model.ResolveReferenceBase(id, tree, nullptr)) return JsonValue();
		return tree;
	}


	/** 解決結果の木で道筋をたどったノード(無ければ Null) */
	JsonValue ResolvedChildOf(const aq::level::LevelEditModel& model, const uint32_t id, const editor::OverrideChildPath& path)
	{
		const JsonValue  tree = ResolvedTreeOf(model, id);
		const JsonValue* node = editor::OverrideEdit::FindResolvedNode(tree, path);
		return (node != nullptr) ? *node : JsonValue();
	}


	/** override の変換 1 つを SetOverridesCommand で実行する(基準の木は実行の前に取る) */
	bool ExecuteChildEdit(aq::level::LevelEditModel& model, const uint32_t id,
	                      const std::function<bool(JsonValue&, const JsonValue&)>& edit, const char* commandName = "Child Edit")
	{
		const JsonValue base = BaseTreeOf(model, id);
		editor::SetOverridesCommand command(id, [edit, base](JsonValue& overrides)
			{
				return edit(overrides, base);
			}, commandName);
		return command.Execute(model);
	}


	/** overrides.children の項目の名前の並び(override で足した子は外側の name) */
	std::string ItemNames(const JsonValue& overrides)
	{
		std::string out;
		const JsonValue& children = overrides["children"];
		for (size_t i = 0; i < children.Size(); ++i) {
			if (i > 0) out += ",";
			out += children[i]["name"].AsString();
		}
		return out;
	}


	/** overrides.children の中の、name の項目(無ければ Null) */
	JsonValue ItemOf(const JsonValue& overrides, const char* name)
	{
		const JsonValue& children = overrides["children"];
		for (size_t i = 0; i < children.Size(); ++i) {
			if (children[i]["name"].AsString() == name) return children[i];
		}
		return JsonValue();
	}


	/** T17 (b) の試験用 Level を読み込む */
	bool LoadChildTestModel(aq::level::LevelEditModel& model)
	{
		return LoadOverrideTestModel(model, T17_CHILDREN_LEVEL);
	}


	/**
	 * T17 (b) 子の道筋の解決: 基準の子・override で足した子・孫・同名の兄弟・足した参照の子(overrides.name)・自分の overrides を持つ足した子。
	 * RefFull(ChildA の patch・ChildNew の追加・ChildB の削除)も
	 */
	void RunChildStateTest(TestResults& results)
	{
		using editor::OverrideEdit;
		const std::string name = "T17 (b) 子の道筋の解決";

		aq::level::LevelEditModel model;
		if (!LoadChildTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
		const uint32_t  id        = IdOf(model, T17_TREE_REF_NAME);
		const JsonValue overrides = CurrentOverrides(model, id);
		const JsonValue base      = BaseTreeOf(model, id);
		const JsonValue resolved  = ResolvedTreeOf(model, id);
		ReportOnFailure(results, name + " 解決結果の木", TreeOutline(resolved) == T17_TREE_OUTLINE,
			"期待 " + std::string(T17_TREE_OUTLINE) + " / 実際 " + TreeOutline(resolved));

		struct StateCase
		{
			const char*                    label;
			editor::OverrideChildPath      path;
			bool                           found;
			bool                           isAdded;
			bool                           readOnly;
			bool                           canDelete;
			bool                           canAddChild;
		};
		const StateCase cases[] = {
			{ "根",                        {},                                   true,  false, false, false, true  },
			{ "基準の子",                  { "Arm" },                            true,  false, false, true,  true  },
			{ "基準の孫",                  { "Arm", "Hand" },                    true,  false, false, true,  true  },
			{ "同名の兄弟",                { "Twin" },                           true,  false, true,  false, false },
			{ "足した子",                  { "AddedInline" },                    true,  true,  false, true,  true  },
			{ "足した子の子",              { "AddedInline", "AddedGrand" },      true,  true,  false, true,  true  },
			{ "足した参照の子",            { "AddedRefRenamed" },                true,  true,  true,  true,  false },
			{ "足した参照の子の子",        { "AddedRefRenamed", "ChildA" },      true,  true,  true,  false, false },
			{ "自分の overrides を持つ足した子", { "AddedOwn" },                 true,  true,  true,  true,  false },
			{ "無い子",                    { "Missing" },                        false, false, false, false, false },
		};
		for (const StateCase& c : cases) {
			const OverrideEdit::ChildState state = OverrideEdit::GetChildState(overrides, base, resolved, c.path);
			const bool passed = state.found == c.found
				&& (!c.found || (state.isAdded == c.isAdded && state.readOnly == c.readOnly && state.canDelete == c.canDelete
				                 && state.canAddChild == c.canAddChild));
			ReportOnFailure(results, name + " " + c.label, passed,
				"found=" + std::to_string(state.found) + " isAdded=" + std::to_string(state.isAdded) + " readOnly=" + std::to_string(state.readOnly)
				+ " canDelete=" + std::to_string(state.canDelete) + " canAddChild=" + std::to_string(state.canAddChild)
				+ " reason=" + state.readOnlyReason);
		}

		// 項目と基準の対応: 基準の孫の patch の項目と、足した参照の子の項目(解決後の名前で結ぶ)
		{
			const OverrideEdit::ChildState hand  = OverrideEdit::GetChildState(overrides, base, resolved, { "Arm", "Hand" });
			const OverrideEdit::ChildState added = OverrideEdit::GetChildState(overrides, base, resolved, { "AddedRefRenamed" });
			const bool passed = hand.patch["components"]["Transform"]["scale"][0].AsDouble() == 2.0
				&& hand.baseNode["components"]["Transform"]["position"][1].AsDouble() == 1.0
				&& added.patch["name"].AsString() == "AddedRef" && added.patch.Contains("prefab");
			ReportOnFailure(results, name + " 項目と基準の対応", passed,
				"Hand の項目: " + StringifyOneLine(hand.patch) + " / 足した参照の子の項目: " + StringifyOneLine(added.patch));
		}

		// 同名の兄弟の検出
		ReportOnFailure(results, name + " 同名の兄弟の検出",
			OverrideEdit::CountChildrenNamed(resolved, "Twin") == 2 && OverrideEdit::CountChildrenNamed(resolved, "Arm") == 1
			&& OverrideEdit::CountChildrenNamed(resolved, "Missing") == 0, "数が違う");

		// RefFull: ChildA は patch の項目、ChildNew は足した子、ChildB は消されていて無い。Removed children に ChildB
		{
			aq::level::LevelEditModel value;
			if (!LoadValueTestModel(value)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			const uint32_t  fullId       = IdOf(value, VALUE_REF_FULL_NAME);
			const JsonValue fullOverride = CurrentOverrides(value, fullId);
			const JsonValue fullBase     = BaseTreeOf(value, fullId);
			const JsonValue fullResolved = ResolvedTreeOf(value, fullId);
			const OverrideEdit::ChildState root     = OverrideEdit::GetChildState(fullOverride, fullBase, fullResolved, {});
			const OverrideEdit::ChildState childA   = OverrideEdit::GetChildState(fullOverride, fullBase, fullResolved, { "ChildA" });
			const OverrideEdit::ChildState childNew = OverrideEdit::GetChildState(fullOverride, fullBase, fullResolved, { "ChildNew" });
			const OverrideEdit::ChildState childB   = OverrideEdit::GetChildState(fullOverride, fullBase, fullResolved, { "ChildB" });
			const bool passed = TreeOutline(fullResolved) == "RefFullRenamed(ChildA,ChildNew)"
				&& childA.found && !childA.isAdded && childA.patch["components"]["Transform"]["position"][1].AsDouble() == 1.0
				&& childNew.found && childNew.isAdded && !childNew.readOnly
				&& !childB.found && OverrideEdit::GetRemovedChildren(root) == std::vector<std::string>{ "ChildB" };
			ReportOnFailure(results, name + " RefFull", passed, "解決結果: " + TreeOutline(fullResolved));
		}
	}


	/** T17 (b) 子の値の書き込みと Revert(項目が無ければ作る・空になれば親の項目まで消える・足した子は項目を直接書く・足した参照の子孫は書けない) */
	void RunChildValueTest(TestResults& results)
	{
		using editor::OverrideEdit;
		const std::string name = "T17 (b) 子の値";

		// 基準の子: 書いて、戻すと元の JSON
		{
			aq::level::LevelEditModel model;
			if (!LoadChildTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			const uint32_t  id       = IdOf(model, T17_TREE_REF_NAME);
			const JsonValue original = model.ToJson();
			const bool written = ExecuteChildEdit(model, id, [](JsonValue& o, const JsonValue& b)
				{
					return OverrideEdit::SetChildField(o, b, { "Arm" }, "Transform", ParseJsonText(R"({"scale":[4,4,4]})"));
				});
			const JsonValue arm = ResolvedChildOf(model, id, { "Arm" });
			ReportOnFailure(results, name + " 基準の子に書く", written && ItemOf(CurrentOverrides(model, id), "Arm")["components"]["Transform"]["scale"][0].AsDouble() == 4.0
				&& arm["components"]["Transform"]["scale"][0].AsDouble() == 4.0 && arm["components"]["Transform"]["position"][0].AsDouble() == 1.0,
				"override: " + StringifyOneLine(CurrentOverrides(model, id)) + " / 解決: " + StringifyOneLine(arm));

			const bool reverted = ExecuteChildEdit(model, id, [](JsonValue& o, const JsonValue& b)
				{
					return OverrideEdit::RevertChildField(o, b, { "Arm" }, "Transform", "scale");
				});
			ReportOnFailure(results, name + " 基準の子の Revert で元に戻る", reverted && JsonEqualsExact(original, model.ToJson()),
				"override: " + StringifyOneLine(CurrentOverrides(model, id)));
		}

		// 孫の Revert で孫の項目が空になり消え、親の項目(Arm)も空になって消える
		{
			aq::level::LevelEditModel model;
			if (!LoadChildTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			const uint32_t id = IdOf(model, T17_TREE_REF_NAME);
			const bool reverted = ExecuteChildEdit(model, id, [](JsonValue& o, const JsonValue& b)
				{
					return OverrideEdit::RevertChildField(o, b, { "Arm", "Hand" }, "Transform", "scale");
				});
			const JsonValue hand = ResolvedChildOf(model, id, { "Arm", "Hand" });
			ReportOnFailure(results, name + " 孫の Revert で空の項目が消える",
				reverted && ItemNames(CurrentOverrides(model, id)) == "AddedInline,AddedRef,AddedOwn"
				&& !hand["components"]["Transform"].Contains("scale") && TreeOutline(ResolvedTreeOf(model, id)) == T17_TREE_OUTLINE,
				"項目: " + ItemNames(CurrentOverrides(model, id)) + " / Hand: " + StringifyOneLine(hand));
		}

		// 項目の無い基準の子: { name } で作って書く(RefPlain の ChildA)
		{
			aq::level::LevelEditModel model;
			if (!LoadValueTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			const uint32_t id = IdOf(model, VALUE_REF_PLAIN_NAME);
			const bool written = ExecuteChildEdit(model, id, [](JsonValue& o, const JsonValue& b)
				{
					return OverrideEdit::SetChildField(o, b, { "ChildA" }, "Transform", ParseJsonText(R"({"position":[7,0,0]})"));
				});
			ReportJsonText(results, name + " 項目が無ければ作る", written, CurrentOverrides(model, id),
				R"({"children":[{"name":"ChildA","components":{"Transform":{"position":[7,0,0]}}}]})");
			ReportOnFailure(results, name + " 項目が無ければ作る(解決結果)",
				ResolvedChildOf(model, id, { "ChildA" })["components"]["Transform"]["position"][0].AsDouble() == 7.0, "値が違う");
		}

		// 足した子・足した子の子: 項目の components を直接書く。足した参照の子孫は書けない
		{
			aq::level::LevelEditModel model;
			if (!LoadChildTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			const uint32_t id = IdOf(model, T17_TREE_REF_NAME);
			const bool written = ExecuteChildEdit(model, id, [](JsonValue& o, const JsonValue& b)
				{
					return OverrideEdit::SetChildField(o, b, { "AddedInline" }, "Transform", ParseJsonText(R"({"position":[9,9,9]})"))
						&& OverrideEdit::SetChildField(o, b, { "AddedInline", "AddedGrand" }, "Transform", ParseJsonText(R"({"scale":[5,5,5]})"));
				});
			const JsonValue item = ItemOf(CurrentOverrides(model, id), "AddedInline");
			const bool passed = written && item["components"]["Transform"]["position"][0].AsDouble() == 9.0
				&& item["children"][0]["components"]["Transform"]["scale"][0].AsDouble() == 5.0
				&& ResolvedChildOf(model, id, { "AddedInline" })["components"]["Transform"]["position"][0].AsDouble() == 9.0
				&& ResolvedChildOf(model, id, { "AddedInline", "AddedGrand" })["components"]["Transform"]["scale"][0].AsDouble() == 5.0;
			ReportOnFailure(results, name + " 足した子と足した子の子", passed, "項目: " + StringifyOneLine(item));

			const JsonValue before   = model.ToJson();
			const bool      rejected = !ExecuteChildEdit(model, id, [](JsonValue& o, const JsonValue& b)
				{
					return OverrideEdit::SetChildField(o, b, { "AddedRefRenamed", "ChildA" }, "Transform", ParseJsonText(R"({"position":[1,1,1]})"));
				});
			ReportOnFailure(results, name + " 足した参照の子孫は書けない", rejected && JsonEqualsExact(before, model.ToJson()),
				rejected ? "モデルが変わった" : "true を返した");
		}
	}


	/** T17 (b) 子の Add / Remove / Restore Component(基準の子は根と同じ規則、足した子は項目の components) */
	void RunChildComponentTest(TestResults& results)
	{
		using editor::OverrideEdit;
		const std::string name = "T17 (b) 子のコンポーネント";
		const JsonValue   defaults = ParseJsonText(R"({"volume":1,"loop":false})");

		aq::level::LevelEditModel model;
		if (!LoadChildTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
		const uint32_t  id       = IdOf(model, T17_TREE_REF_NAME);
		const JsonValue original = model.ToJson();

		const bool added = ExecuteChildEdit(model, id, [&defaults](JsonValue& o, const JsonValue& b)
			{
				return OverrideEdit::AddChildComponent(o, b, { "Arm" }, "AudioSource", defaults);
			});
		ReportOnFailure(results, name + " 基準の子に Add", added && ResolvedChildOf(model, id, { "Arm" })["components"].Contains("AudioSource")
			&& ItemOf(CurrentOverrides(model, id), "Arm")["components"].Contains("AudioSource"), StringifyOneLine(CurrentOverrides(model, id)));

		const bool removed = ExecuteChildEdit(model, id, [](JsonValue& o, const JsonValue& b)
			{
				return OverrideEdit::RemoveChildComponent(o, b, { "Arm" }, "Transform");
			});
		ReportOnFailure(results, name + " 基準の子の基準にある型を Remove", removed && !ResolvedChildOf(model, id, { "Arm" })["components"].Contains("Transform")
			&& ItemOf(CurrentOverrides(model, id), "Arm")["removedComponents"][0].AsString() == "Transform", StringifyOneLine(CurrentOverrides(model, id)));

		const bool restored = ExecuteChildEdit(model, id, [](JsonValue& o, const JsonValue& b)
			{
				return OverrideEdit::RestoreChildComponent(o, b, { "Arm" }, "Transform");
			}) && ExecuteChildEdit(model, id, [](JsonValue& o, const JsonValue& b)
			{
				return OverrideEdit::RemoveChildComponent(o, b, { "Arm" }, "AudioSource");   // 足した型は消すだけ
			});
		ReportOnFailure(results, name + " Restore と足した型の Remove で元に戻る", restored && JsonEqualsExact(original, model.ToJson()),
			StringifyOneLine(CurrentOverrides(model, id)));

		// 足した子: 項目の components に足して消す。Restore は無い
		const bool addedToAdded = ExecuteChildEdit(model, id, [&defaults](JsonValue& o, const JsonValue& b)
			{
				return OverrideEdit::AddChildComponent(o, b, { "AddedInline" }, "AudioSource", defaults);
			});
		const bool inItem = ItemOf(CurrentOverrides(model, id), "AddedInline")["components"].Contains("AudioSource")
			&& ResolvedChildOf(model, id, { "AddedInline" })["components"].Contains("AudioSource");
		const bool removedFromAdded = ExecuteChildEdit(model, id, [](JsonValue& o, const JsonValue& b)
			{
				return OverrideEdit::RemoveChildComponent(o, b, { "AddedInline" }, "AudioSource");
			});
		const bool noRestore = !ExecuteChildEdit(model, id, [](JsonValue& o, const JsonValue& b)
			{
				return OverrideEdit::RestoreChildComponent(o, b, { "AddedInline" }, "AudioSource");
			});
		ReportOnFailure(results, name + " 足した子", addedToAdded && inItem && removedFromAdded && noRestore && JsonEqualsExact(original, model.ToJson()),
			StringifyOneLine(CurrentOverrides(model, id)));
	}


	/** T17 (b) 子を足す(空き名・基準と removedChildren と重ならない・基準の子の下・足した子の下・足した参照の子の下は false) */
	void RunChildAddTest(TestResults& results)
	{
		using editor::OverrideEdit;
		const std::string name = "T17 (b) 子を足す";
		const JsonValue   transform = ParseJsonText(R"({"position":[0,0,0]})");

		// 空き名: RefFull は基準(ChildA / ChildB)・removedChildren(ChildB)・足した項目(ChildNew)と重ならない
		{
			aq::level::LevelEditModel value;
			if (!LoadValueTestModel(value)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			const uint32_t  fullId    = IdOf(value, VALUE_REF_FULL_NAME);
			const JsonValue overrides = CurrentOverrides(value, fullId);
			const JsonValue base      = BaseTreeOf(value, fullId);
			const std::string removedName = OverrideEdit::FindFreeChildName(overrides, base, {}, "ChildB");
			const std::string baseName    = OverrideEdit::FindFreeChildName(overrides, base, {}, "ChildA");
			const std::string itemName    = OverrideEdit::FindFreeChildName(overrides, base, {}, "ChildNew");
			const std::string freeName    = OverrideEdit::FindFreeChildName(overrides, base, {});
			ReportOnFailure(results, name + " 空き名", removedName == "ChildB_1" && baseName == "ChildA_1" && itemName == "ChildNew_1" && freeName == "Node",
				removedName + " / " + baseName + " / " + itemName + " / " + freeName);
		}

		aq::level::LevelEditModel model;
		if (!LoadChildTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
		const uint32_t id = IdOf(model, T17_TREE_REF_NAME);

		// 参照ノードの子として 2 回足す: Node、Node_1
		std::string first;
		std::string second;
		const bool addedRoot = ExecuteChildEdit(model, id, [&transform, &first](JsonValue& o, const JsonValue& b)
			{
				return OverrideEdit::AddChild(o, b, {}, transform, &first);
			}) && ExecuteChildEdit(model, id, [&transform, &second](JsonValue& o, const JsonValue& b)
			{
				return OverrideEdit::AddChild(o, b, {}, transform, &second);
			});
		const JsonValue nodeItem = ItemOf(CurrentOverrides(model, id), "Node");
		ReportOnFailure(results, name + " 参照ノードの子", addedRoot && first == "Node" && second == "Node_1"
			&& JsonEqualsExact(nodeItem, ParseJsonText(R"({"name":"Node","components":{"Transform":{"position":[0,0,0]}}})"))
			&& TreeOutline(ResolvedTreeOf(model, id))
				== "TreeRef(Arm(Hand),Twin,Twin,AddedInline(AddedGrand),AddedRefRenamed(ChildA,ChildB),AddedOwn,Node,Node_1)",
			first + " / " + second + " / " + TreeOutline(ResolvedTreeOf(model, id)));

		// 基準の子(Arm)の下と、足した子(AddedInline)の下
		const bool addedNested = ExecuteChildEdit(model, id, [&transform](JsonValue& o, const JsonValue& b)
			{
				return OverrideEdit::AddChild(o, b, { "Arm" }, transform) && OverrideEdit::AddChild(o, b, { "AddedInline" }, transform);
			});
		ReportOnFailure(results, name + " 基準の子と足した子の下", addedNested
			&& TreeOutline(ResolvedChildOf(model, id, { "Arm" })) == "Arm(Hand,Node)"
			&& TreeOutline(ResolvedChildOf(model, id, { "AddedInline" })) == "AddedInline(AddedGrand,Node)"
			&& ItemOf(CurrentOverrides(model, id), "AddedInline")["children"].Size() == 2,
			TreeOutline(ResolvedTreeOf(model, id)));

		// 足した参照の子の下には足せない
		const JsonValue before   = model.ToJson();
		const bool      rejected = !ExecuteChildEdit(model, id, [&transform](JsonValue& o, const JsonValue& b)
			{
				return OverrideEdit::AddChild(o, b, { "AddedRefRenamed" }, transform);
			});
		ReportOnFailure(results, name + " 足した参照の子の下は false", rejected && JsonEqualsExact(before, model.ToJson()),
			rejected ? "モデルが変わった" : "true を返した");
	}


	/** T17 (b) 子を消す・戻す(基準にある子は removedChildren、足した子は項目を消す。overrides.name を持つ足した参照の子も) */
	void RunChildDeleteTest(TestResults& results)
	{
		using editor::OverrideEdit;
		const std::string name = "T17 (b) 子を消す・戻す";

		aq::level::LevelEditModel model;
		if (!LoadChildTestModel(model)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
		const uint32_t id = IdOf(model, T17_TREE_REF_NAME);

		// 基準の子: removedChildren に足し、その名前の patch の項目を消す
		const bool deletedBase = ExecuteChildEdit(model, id, [](JsonValue& o, const JsonValue& b)
			{
				return OverrideEdit::DeleteChild(o, b, { "Arm" });
			});
		ReportOnFailure(results, name + " 基準の子", deletedBase && ItemNames(CurrentOverrides(model, id)) == "AddedInline,AddedRef,AddedOwn"
			&& CurrentOverrides(model, id)["removedChildren"][0].AsString() == "Arm"
			&& TreeOutline(ResolvedTreeOf(model, id)) == "TreeRef(Twin,Twin,AddedInline(AddedGrand),AddedRefRenamed(ChildA,ChildB),AddedOwn)",
			StringifyOneLine(CurrentOverrides(model, id)));

		// 戻す: removedChildren が空になりキーごと消え、基準の値で戻る(消したときの patch は戻らない)
		const bool restored = ExecuteChildEdit(model, id, [](JsonValue& o, const JsonValue& b)
			{
				return OverrideEdit::RestoreChild(o, b, {}, "Arm");
			});
		ReportOnFailure(results, name + " 戻す", restored && !CurrentOverrides(model, id).Contains("removedChildren")
			&& TreeOutline(ResolvedTreeOf(model, id)) == T17_TREE_OUTLINE
			&& !ResolvedChildOf(model, id, { "Arm", "Hand" })["components"]["Transform"].Contains("scale"),
			StringifyOneLine(CurrentOverrides(model, id)));

		// 足した子・overrides.name を持つ足した参照の子(解決後の名前で探す)・足した子の子: 項目を消すだけ
		const bool deletedAdded = ExecuteChildEdit(model, id, [](JsonValue& o, const JsonValue& b)
			{
				return OverrideEdit::DeleteChild(o, b, { "AddedInline", "AddedGrand" })
					&& OverrideEdit::DeleteChild(o, b, { "AddedRefRenamed" })
					&& OverrideEdit::DeleteChild(o, b, { "AddedOwn" });
			});
		const JsonValue inlineItem = ItemOf(CurrentOverrides(model, id), "AddedInline");
		ReportOnFailure(results, name + " 足した子", deletedAdded && ItemNames(CurrentOverrides(model, id)) == "AddedInline"
			&& !inlineItem.Contains("children") && !CurrentOverrides(model, id).Contains("removedChildren")
			&& TreeOutline(ResolvedTreeOf(model, id)) == "TreeRef(Arm(Hand),Twin,Twin,AddedInline)",
			StringifyOneLine(CurrentOverrides(model, id)));

		// 孫(基準の子の下の基準の子): 親の項目の removedChildren に足し、孫の patch の項目を消す
		const bool deletedGrand = ExecuteChildEdit(model, id, [](JsonValue& o, const JsonValue& b)
			{
				return OverrideEdit::DeleteChild(o, b, { "Arm", "Hand" });
			});
		ReportJsonText(results, name + " 基準の孫", deletedGrand, ItemOf(CurrentOverrides(model, id), "Arm"),
			R"({"name":"Arm","removedChildren":["Hand"]})");

		// 消せないもの: 足した参照の子の子孫、消し済み、道筋が空
		{
			aq::level::LevelEditModel fresh;
			if (!LoadChildTestModel(fresh)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			const uint32_t  freshId = IdOf(fresh, T17_TREE_REF_NAME);
			const JsonValue before  = fresh.ToJson();
			const bool rejected = !ExecuteChildEdit(fresh, freshId, [](JsonValue& o, const JsonValue& b)
				{
					return OverrideEdit::DeleteChild(o, b, { "AddedRefRenamed", "ChildA" });
				}) && !ExecuteChildEdit(fresh, freshId, [](JsonValue& o, const JsonValue& b)
				{
					return OverrideEdit::DeleteChild(o, b, {});
				});
			ReportOnFailure(results, name + " 消せないものは false", rejected && JsonEqualsExact(before, fresh.ToJson()),
				rejected ? "モデルが変わった" : "true を返した");
		}

		// RefFull: 足した ChildNew を消し、消されていた ChildB を戻し、基準の ChildA を消す
		{
			aq::level::LevelEditModel value;
			if (!LoadValueTestModel(value)) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			const uint32_t fullId = IdOf(value, VALUE_REF_FULL_NAME);
			const bool edited = ExecuteChildEdit(value, fullId, [](JsonValue& o, const JsonValue& b)
				{
					return OverrideEdit::DeleteChild(o, b, { "ChildNew" }) && OverrideEdit::RestoreChild(o, b, {}, "ChildB")
						&& OverrideEdit::DeleteChild(o, b, { "ChildA" });
				});
			const JsonValue overrides = CurrentOverrides(value, fullId);
			ReportOnFailure(results, name + " RefFull", edited && !overrides.Contains("children")
				&& overrides["removedChildren"].Size() == 1 && overrides["removedChildren"][0].AsString() == "ChildA"
				&& TreeOutline(ResolvedTreeOf(value, fullId)) == "RefFullRenamed(ChildB)",
				StringifyOneLine(overrides) + " / " + TreeOutline(ResolvedTreeOf(value, fullId)));
		}
	}


	/** T17 (b) 子の操作の SetOverridesCommand の実行・取り消し・やり直し(RefFull・TreeRef) */
	void RunChildUndoTest(TestResults& results)
	{
		using editor::OverrideEdit;
		const std::string name = "T17 (b) 子の操作の Undo";

		struct UndoCase
		{
			const char*                                         label;
			bool                                                useChildLevel;   // true = T17_Children の TreeRef、false = T6_Overrides の RefFull
			std::function<bool(JsonValue&, const JsonValue&)>   edit;
		};
		const JsonValue transform = ParseJsonText(R"({"position":[0,0,0]})");
		const UndoCase cases[] = {
			{ "孫の値",           true,  [](JsonValue& o, const JsonValue& b) { return OverrideEdit::SetChildField(o, b, { "Arm", "Hand" }, "Transform", ParseJsonText(R"({"position":[3,3,3]})")); } },
			{ "子を足す",         true,  [transform](JsonValue& o, const JsonValue& b) { return OverrideEdit::AddChild(o, b, { "AddedInline" }, transform); } },
			{ "基準の子を消す",   true,  [](JsonValue& o, const JsonValue& b) { return OverrideEdit::DeleteChild(o, b, { "Arm" }); } },
			{ "RefFull の ChildA の値", false, [](JsonValue& o, const JsonValue& b) { return OverrideEdit::SetChildField(o, b, { "ChildA" }, "Transform", ParseJsonText(R"({"scale":[2,2,2]})")); } },
			{ "RefFull の ChildB を戻す", false, [](JsonValue& o, const JsonValue& b) { return OverrideEdit::RestoreChild(o, b, {}, "ChildB"); } },
			{ "RefFull の ChildNew を消す", false, [](JsonValue& o, const JsonValue& b) { return OverrideEdit::DeleteChild(o, b, { "ChildNew" }); } },
		};
		for (const UndoCase& c : cases) {
			aq::level::LevelEditModel model;
			const bool loaded = c.useChildLevel ? LoadChildTestModel(model) : LoadValueTestModel(model);
			if (!loaded) { Report(results, name, false, "試験用 Level を読み込めない"); return; }
			const uint32_t  id   = IdOf(model, c.useChildLevel ? T17_TREE_REF_NAME : VALUE_REF_FULL_NAME);
			const JsonValue base = BaseTreeOf(model, id);
			const auto      edit = c.edit;
			editor::SetOverridesCommand command(id, [edit, base](JsonValue& overrides)
				{
					return edit(overrides, base);
				}, editor::SetOverridesCommand::NAME_SET_FIELD);
			CheckUndoRedo(results, name + " " + c.label, model, command);
		}
	}


	/** T17 (c) の一時フォルダの名前(一時ディレクトリの下。試験の終わりに消す) */
	static constexpr const char* T17_APPLY_TEMP_DIR = "ReflectionTest_T17_Apply";

	/** T17 (c) の試験用 Prefab の先頭のコメント(適用の後も残ること) */
	static constexpr const char* T17_APPLY_COMMENTS = "// T17 (c) apply test prefab\n// second line\n";

	/** T17 (c) の試験用 Prefab(根は実体。登録されていない型と子を持つ) */
	static constexpr const char* T17_APPLY_BASE_JSON = R"({
  "name": "ApplyBase",
  "components": {
    "Transform": { "position": [0, 0, 0] },
    "Spawner": { "interval": 1, "maxCount": 3 },
    "AudioListener": {},
    "T17UnknownComponent": { "x": 1 }
  },
  "children": [
    { "name": "Kid", "components": { "Transform": { "position": [0, 1, 0] } } }
  ]
}
)";

	/** T17 (c) の試験用 Level(A: 適用できる、B: 根が参照の Prefab、C: 根に overrides がある Prefab、D: 根の overrides が空、Solid: 実体ノード) */
	static constexpr const char* T17_APPLY_LEVEL_JSON = R"({
  "name": "T17_Apply",
  "entities": [
    { "name": "A", "prefab": "Base.prefab.json",
      "overrides": {
        "components": { "Spawner": { "interval": 2.5 }, "Transform": { "scale": [2, 2, 2] } },
        "addedComponents": { "AudioSource": { "volume": 0.5 } },
        "removedComponents": ["AudioListener"],
        "children": [ { "name": "Kid", "components": { "Transform": { "position": [0, 5, 0] } } } ]
      } },
    { "name": "B", "prefab": "RootRef.prefab.json", "overrides": { "components": { "Spawner": { "interval": 9 } } } },
    { "name": "C", "prefab": "RootOverrides.prefab.json", "overrides": { "components": { "Transform": { "scale": [3, 3, 3] } } } },
    { "name": "D", "prefab": "EmptyOverrides.prefab.json" },
    { "name": "Solid", "components": { "Transform": {} } }
  ]
}
)";


	/** text をそのままファイルへ書く(バイナリ。改行を変えない) */
	bool WriteTextFile(const std::filesystem::path& path, const std::string& text)
	{
		std::ofstream ofs(path, std::ios::out | std::ios::trunc | std::ios::binary);
		if (!ofs.is_open()) return false;
		ofs << text;
		return ofs.good();
	}


	/** T17 (c) の一時フォルダに試験用の Prefab と Level を書く */
	bool WriteApplyTestFiles(const std::filesystem::path& root)
	{
		return WriteTextFile(root / "Base.prefab.json", std::string(T17_APPLY_COMMENTS) + T17_APPLY_BASE_JSON)
			&& WriteTextFile(root / "RootRef.prefab.json", R"({ "name": "RootRef", "prefab": "Base.prefab.json" })")
			&& WriteTextFile(root / "RootOverrides.prefab.json",
				R"({ "name": "RootOv", "components": { "Transform": {} }, "overrides": { "name": "Renamed" } })")
			&& WriteTextFile(root / "EmptyOverrides.prefab.json", R"({ "name": "EmptyOv", "components": { "Transform": {} }, "overrides": {} })")
			&& WriteTextFile(root / "Level.level.json", T17_APPLY_LEVEL_JSON);
	}


	/** root の下に .tmp で終わるファイルが残っていない */
	bool HasNoTempFiles(const std::filesystem::path& root)
	{
		namespace fs = std::filesystem;
		std::error_code ec;
		for (fs::recursive_directory_iterator it(root, ec), end; !ec && it != end; it.increment(ec)) {
			if (it->path().extension() == ".tmp") return false;
		}
		return true;
	}


	/** T17 (c) JsonSerializer::WriteFileAtomic: 先頭のコメントと JSON を書き、上書きでき、一時ファイルを残さない。書けない場所は false */
	void RunWriteFileAtomicTest(TestResults& results, const std::filesystem::path& root)
	{
		const std::string name = "T17 (c) WriteFileAtomic";
		const std::string path = (root / "Atomic.json").string();

		const JsonValue first  = ParseJsonText(R"({"a":1})");
		const JsonValue second = ParseJsonText(R"({"a":2,"b":[1,2]})");
		const bool wroteFirst  = aq::util::JsonSerializer::WriteFileAtomic(path.c_str(), first, "// atomic\n");
		const bool firstText   = ReadWholeFile(path) == "// atomic\n" + aq::util::JsonSerializer::Stringify(first);
		const bool wroteSecond = aq::util::JsonSerializer::WriteFileAtomic(path.c_str(), second, "");
		const bool secondText  = ReadWholeFile(path) == aq::util::JsonSerializer::Stringify(second);
		ReportOnFailure(results, name + " 書き込みと上書き", wroteFirst && firstText && wroteSecond && secondText && HasNoTempFiles(root),
			"中身: " + ReadWholeFile(path));

		// 無いフォルダの中へは書けない(一時ファイルも残らない)
		const std::filesystem::path missing = root / "NoSuchFolder" / "x.json";
		const bool rejected = !aq::util::JsonSerializer::WriteFileAtomic(missing.string().c_str(), first, "");
		std::error_code ec;
		ReportOnFailure(results, name + " 書けない場所は false", rejected && !std::filesystem::exists(missing, ec)
			&& !std::filesystem::exists(missing.string() + ".tmp", ec), rejected ? "ファイルが残った" : "true を返した");
	}


	/** T17 (c) ApplyOverridesToRoot と StripRootComponentOverrides(純粋な変換) */
	void RunApplyTransformTest(TestResults& results)
	{
		const std::string name = "T17 (c) 根への当て方";
		{
			JsonValue root = ParseJsonText(R"({"name":"R","components":{"Spawner":{"interval":1,"maxCount":3},"AudioListener":{},
				"Transform":{"position":[0,0,0]}},"children":[{"name":"K"}]})");
			const JsonValue overrides = ParseJsonText(R"({"components":{"Spawner":{"interval":2},"AudioListener":{"x":1}},
				"addedComponents":{"AudioSource":{"volume":0.5},"Transform":{"scale":[2,2,2]}},"removedComponents":["AudioListener"]})");
			const bool applied = editor::PrefabApply::ApplyOverridesToRoot(root, overrides);
			ReportJsonText(results, name + " Merge・置き換え・除去", applied, root,
				R"({"name":"R","components":{"Spawner":{"interval":2,"maxCount":3},"Transform":{"scale":[2,2,2]},"AudioSource":{"volume":0.5}},
				"children":[{"name":"K"}]})");
		}
		{
			JsonValue notObject = ParseJsonText("[1]");
			ReportOnFailure(results, name + " 根がオブジェクトでなければ false",
				!editor::PrefabApply::ApplyOverridesToRoot(notObject, JsonValue::MakeObject()), "true を返した");
		}
		{
			const JsonValue stripped = editor::PrefabApply::StripRootComponentOverrides(ParseJsonText(
				R"({"name":"N","components":{"A":{}},"addedComponents":{"B":{}},"removedComponents":["C"],"children":[{"name":"K"}],"removedChildren":["X"]})"));
			ReportJsonText(results, name + " 根のコンポーネントの override を除く(子と名前は残る)", true, stripped,
				R"({"name":"N","children":[{"name":"K"}],"removedChildren":["X"]})");
		}
	}


	/** T17 (c) CheckTarget: 根が実体で overrides が無い(または空)なら適用できる。根が参照・根に overrides・実体ノードは拒む */
	void RunApplyCheckTest(TestResults& results, const std::filesystem::path& root)
	{
		const std::string name = "T17 (c) 適用できるかの判定";
		aq::level::LevelEditModel model;
		if (!model.LoadFile((root / "Level.level.json").string())) { Report(results, name, false, "試験用 Level を読み込めない"); return; }

		std::error_code ec;
		const editor::PrefabApply::Target a = editor::PrefabApply::CheckTarget(model, IdOf(model, "A"));
		ReportOnFailure(results, name + " 適用できる", a.canApply && std::filesystem::equivalent(a.realPath, root / "Base.prefab.json", ec),
			"reason: " + a.reason + " / realPath: " + a.realPath);

		const editor::PrefabApply::Target d = editor::PrefabApply::CheckTarget(model, IdOf(model, "D"));
		ReportOnFailure(results, name + " 根の overrides が空なら適用できる", d.canApply, "reason: " + d.reason);

		const editor::PrefabApply::Target b     = editor::PrefabApply::CheckTarget(model, IdOf(model, "B"));
		const editor::PrefabApply::Target c     = editor::PrefabApply::CheckTarget(model, IdOf(model, "C"));
		const editor::PrefabApply::Target solid = editor::PrefabApply::CheckTarget(model, IdOf(model, "Solid"));
		ReportOnFailure(results, name + " 根が参照・根に overrides・実体ノードは拒む(理由つき)",
			!b.canApply && !b.reason.empty() && !c.canApply && !c.reason.empty() && !solid.canApply && !solid.reason.empty()
			&& b.reason != c.reason,
			"B: " + b.reason + " / C: " + c.reason + " / Solid: " + solid.reason);
	}


	/**
	 * T17 (c) 適用: 根の components に Merge・addedComponents の置き換え・removedComponents の除去、先頭のコメントと読めない型と子が残る、
	 * 一時ファイルが残らない、適用後の override が子だけになり解決結果が適用前と同じ。拒む Prefab はファイルもモデルも変えない
	 */
	void RunApplyTest(TestResults& results, const std::filesystem::path& root)
	{
		const std::string name = "T17 (c) 適用";
		aq::level::LevelEditModel model;
		if (!model.LoadFile((root / "Level.level.json").string())) { Report(results, name, false, "試験用 Level を読み込めない"); return; }

		const uint32_t  id              = IdOf(model, "A");
		const JsonValue resolvedBefore  = ResolvedComponentsOf(model, id);
		const JsonValue kidBefore       = ResolvedChildOf(model, id, { "Kid" });
		const std::string basePath      = (root / "Base.prefab.json").string();

		std::string realPath;
		std::string error;
		const bool applied = editor::PrefabApply::Apply(model, id, realPath, error);
		std::error_code ec;
		ReportOnFailure(results, name + " 実際のパスに書く", applied && std::filesystem::equivalent(realPath, basePath, ec) && HasNoTempFiles(root),
			"error: " + error + " / realPath: " + realPath);

		// ファイル: 根のコンポーネントに当たり、先頭のコメント・読めない型・名前・子が残る
		const JsonValue written = aq::util::JsonParser::ParseFile(basePath.c_str());
		ReportJsonText(results, name + " 根の components", applied, written["components"],
			R"({"Transform":{"position":[0,0,0],"scale":[2,2,2]},"Spawner":{"interval":2.5,"maxCount":3},
			"T17UnknownComponent":{"x":1},"AudioSource":{"volume":0.5}})");
		const JsonValue original = ParseJsonText(T17_APPLY_BASE_JSON);
		ReportOnFailure(results, name + " 先頭のコメント・名前・子が残る",
			aq::util::JsonParser::ReadLeadingComments(basePath.c_str()) == T17_APPLY_COMMENTS
			&& written["name"].AsString() == "ApplyBase" && JsonEqualsExact(written["children"], original["children"]),
			"コメント: " + aq::util::JsonParser::ReadLeadingComments(basePath.c_str()) + " / 子: " + StringifyOneLine(written["children"]));

		// モデル: 根のコンポーネントの override が消え、子の override は残る。解決結果は適用の前と同じ
		ReportJsonText(results, name + " override は子だけになる", applied, CurrentOverrides(model, id),
			R"({"children":[{"name":"Kid","components":{"Transform":{"position":[0,5,0]}}}]})");
		const JsonValue resolvedAfter = ResolvedComponentsOf(model, id);
		const JsonValue kidAfter      = ResolvedChildOf(model, id, { "Kid" });
		ReportOnFailure(results, name + " 解決結果が適用の前と同じ", JsonEqualsExact(resolvedBefore, resolvedAfter) && JsonEqualsExact(kidBefore, kidAfter),
			"前 " + StringifyOneLine(resolvedBefore) + " / 後 " + StringifyOneLine(resolvedAfter));

		// 拒む Prefab: ファイルもモデルも変えない
		{
			const std::string refText  = ReadWholeFile((root / "RootRef.prefab.json").string());
			const std::string ovText   = ReadWholeFile((root / "RootOverrides.prefab.json").string());
			const JsonValue   before   = model.ToJson();
			std::string       refPath;
			std::string       refError;
			std::string       ovError;
			const bool rejected = !editor::PrefabApply::Apply(model, IdOf(model, "B"), refPath, refError)
				&& !editor::PrefabApply::Apply(model, IdOf(model, "C"), refPath, ovError);
			ReportOnFailure(results, name + " 拒む Prefab はファイルもモデルも変えない", rejected && !refError.empty() && !ovError.empty()
				&& refText == ReadWholeFile((root / "RootRef.prefab.json").string())
				&& ovText == ReadWholeFile((root / "RootOverrides.prefab.json").string())
				&& JsonEqualsExact(before, model.ToJson()), rejected ? "ファイルかモデルが変わった" : "true を返した");
		}
	}


	/**
	 * T17 (c) 適用の後の履歴: EditorContext は試験で作れない(編集モデルを Level エディタのパネルから探し、AppHost の実行モードを見る)ので、
	 * 適用の後に EditorContext が呼ぶ CommandHistory::Clear の後の状態(履歴が空で、保存の印がどの状態とも一致しない = dirty)を確かめる
	 */
	void RunApplyHistoryTest(TestResults& results)
	{
		aq::level::LevelEditModel model;
		editor::CommandHistory    history;
		PushHistoryTestCommand(history, model);
		history.MarkSaved();
		const bool savedBefore = history.IsAtSavedState();
		history.Clear();
		ReportOnFailure(results, "T17 (c) 適用の後の履歴が空で dirty",
			savedBefore && !history.CanUndo() && !history.CanRedo() && !history.IsAtSavedState(),
			"undo=" + std::to_string(history.GetUndoCount()) + " redo=" + std::to_string(history.GetRedoCount())
			+ " saved=" + std::to_string(history.IsAtSavedState()));
	}


	/** T17 (c) Prefab への適用(E12c)。一時フォルダに試験用の Prefab と Level を書いて行い、終わりに消す */
	void RunPrefabApplyTests(TestResults& results)
	{
		namespace fs = std::filesystem;

		std::error_code ec;
		fs::path        tempRoot = fs::temp_directory_path(ec) / T17_APPLY_TEMP_DIR;
		fs::remove_all(tempRoot, ec);
		fs::create_directories(tempRoot, ec);
		// macOS の一時フォルダは /var が /private/var へのリンクなので、実際のパスと比べられるようリンクを解く(T15 (b) と同じ)
		const fs::path canonicalRoot = fs::canonical(tempRoot, ec);
		if (!ec) tempRoot = canonicalRoot;

		if (!WriteApplyTestFiles(tempRoot)) {
			Report(results, "T17 (c)", false, "試験用のファイルを書けない: " + tempRoot.string());
		} else {
			RunWriteFileAtomicTest(results, tempRoot);
			RunApplyTransformTest(results);
			RunApplyCheckTest(results, tempRoot);
			RunApplyTest(results, tempRoot);
			RunApplyHistoryTest(results);
		}

		fs::remove_all(tempRoot, ec);
	}


	/**
	 * T17 Prefab 参照ノードの override の編集(Debug)
	 *
	 * (a)(E12a)根のコンポーネントの override、(b)(E12b)子の override、(c)(E12c)Prefab への適用(一時フォルダで行う)。
	 * Editor の OverrideEdit.cpp と Commands/OverrideCommands.cpp を直接コンパイルして試す(画面も Engine も作らない。
	 * drawEditPtr の矩形の出力だけは T4 / T5 と同じ画面無しの ImGui を使う)
	 */
	void RunReferenceOverrideTests(TestResults& results)
	{
		RunOverrideMarkTest(results);
		RunOverrideSetFieldTest(results);
		RunOverrideRevertTest(results);
		RunOverrideAddRemoveTest(results);
		RunOverrideRoundTripTest(results);
		RunOverrideBaseTest(results);
		RunOverrideCommandTest(results);
		RunOverrideMixedUndoTest(results);
		RunOverrideResolveTest(results);
		RunOverrideNestedKeyTest(results);
		RunDrawEditRectsTest(results);

		RunChildStateTest(results);
		RunChildValueTest(results);
		RunChildComponentTest(results);
		RunChildAddTest(results);
		RunChildDeleteTest(results);
		RunChildUndoTest(results);

		RunPrefabApplyTests(results);
	}
#endif


	/** T18 (a) の一時フォルダの名前(一時ディレクトリの下。試験の終わりに消す) */
	static constexpr const char* T18_TEMP_DIR = "ReflectionTest_T18";

	/** T18 (a) の試験用の GUID(表に載せるもの) */
	static constexpr const char* T18_GUID_MODEL     = "0123456789abcdef0123456789abcdef";
	static constexpr const char* T18_GUID_BOX       = "11111111111111111111111111111111";
	static constexpr const char* T18_GUID_INNER     = "22222222222222222222222222222222";
	static constexpr const char* T18_GUID_SUB_LEVEL = "33333333333333333333333333333333";
	static constexpr const char* T18_GUID_PARTICLE  = "44444444444444444444444444444444";

	/** T18 (a) の表に無い GUID */
	static constexpr const char* T18_GUID_MISSING   = "fedcba9876543210fedcba9876543210";

	/** T18 (a) の AssetDatabase の孤立した .meta の GUID */
	static constexpr const char* T18_GUID_ORPHAN    = "55555555555555555555555555555555";


	/** T18 (a): 失敗したときだけ詳細を付けて報告する(全構成で使うので、Debug だけにある ReportOnFailure とは別に持つ) */
	void ReportT18(TestResults& results, const std::string& testName, const bool passed, const std::string& detail)
	{
		Report(results, testName, passed, passed ? std::string() : detail);
	}


	/** T18 (a): text をそのままファイルへ書く(親のフォルダも作る。全構成で使うので T17 (c) の WriteTextFile とは別に持つ) */
	bool WriteT18File(const std::filesystem::path& path, const std::string& text)
	{
		std::error_code ec;
		std::filesystem::create_directories(path.parent_path(), ec);
		std::ofstream ofs(path, std::ios::out | std::ios::trunc | std::ios::binary);
		if (!ofs.is_open()) return false;
		ofs << text;
		return ofs.good();
	}


	/** T18 (a): ファイルを JSON として読む(読めなければ Null) */
	JsonValue ReadT18Json(const std::filesystem::path& path)
	{
		std::ifstream ifs(path, std::ios::in | std::ios::binary);
		if (!ifs.is_open()) return JsonValue();
		const std::string text((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
		return aq::util::JsonParser::ParseString(text);
	}


	/** T18 (a): .meta の GUID を読む(読めなければ空) */
	std::string ReadT18MetaGuid(const std::filesystem::path& metaPath)
	{
		const JsonValue meta = ReadT18Json(metaPath);
		return meta["guid"].IsString() ? meta["guid"].AsString() : std::string();
	}


	/** T18 (a): 2 つの解決済みのノードが同じか(名前・コンポーネントの JSON・子を再帰で) */
	bool SamePrefabNode(const aq::ecs::PrefabNodeData& a, const aq::ecs::PrefabNodeData& b)
	{
		if (a.name != b.name || !JsonEqualsExact(a.components, b.components) || a.children.size() != b.children.size()) return false;
		for (size_t i = 0; i < a.children.size(); ++i) {
			if (!SamePrefabNode(a.children[i], b.children[i])) return false;
		}
		return true;
	}


	/** T18 (a) IsAssetGuid / IsAssetGuidReference: 小文字の 16 進 32 文字だけが GUID。31 / 33 文字・大文字・パス・`#` 付き */
	void RunAssetGuidCheckTest(TestResults& results)
	{
		struct Case
		{
			const char* name;
			const char* input;
			bool        isGuid;
			bool        isReference;
		};
		const Case cases[] = {
			{ "GUID",               "0123456789abcdef0123456789abcdef",      true,  true  },
			{ "31 文字",            "0123456789abcdef0123456789abcde",       false, false },
			{ "33 文字",            "0123456789abcdef0123456789abcdef0",     false, false },
			{ "大文字",             "0123456789ABCDEF0123456789abcdef",      false, false },
			{ "16 進でない文字",    "0123456789abcdeg0123456789abcdef",      false, false },
			{ "パス",               "Assets/Models/Hero.fbx",                false, false },
			{ "'.' を含む 32 文字", "0123456789abcdef0123456789abcd.f",      false, false },
			{ "空",                 "",                                      false, false },
			{ "#サブアセット付き",  "0123456789abcdef0123456789abcdef#Idle", false, true  },
			{ "GUID の後が # でない", "0123456789abcdef0123456789abcdef/x",  false, false },
		};
		for (const Case& c : cases) {
			const bool isGuid      = aq::res::IsAssetGuid(c.input);
			const bool isReference = aq::res::IsAssetGuidReference(c.input);
			ReportT18(results, std::string("T18 (a) IsAssetGuid ") + c.name, isGuid == c.isGuid && isReference == c.isReference,
				"IsAssetGuid " + std::to_string(isGuid) + " / IsAssetGuidReference " + std::to_string(isReference));
		}
	}


	/** T18 (a) AssetManifest: 一時フォルダのマニフェストで GUID・"<guid>#Idle"・パス・表に無い GUID を解決し、LoadFromFile / Reload で表が差し替わる */
	void RunAssetManifestTest(TestResults& results, const std::filesystem::path& root)
	{
		const std::string name = "T18 (a) AssetManifest";
		const std::filesystem::path first  = root / "Manifest1.json";
		const std::filesystem::path second = root / "Manifest2.json";
		// GUID でないキー・文字列でない値は読み飛ばされる
		const bool wrote = WriteT18File(first, std::string(R"({ "version": 1, "assets": { ")") + T18_GUID_MODEL + R"(": "Assets/Models/Hero.fbx", ")"
				+ T18_GUID_BOX + R"(": "Assets/Prefabs/Box.prefab.json", "NotAGuid": "Assets/x.png", ")" + T18_GUID_INNER + R"(": 5 } })")
			&& WriteT18File(second, std::string(R"({ "version": 1, "assets": { ")") + T18_GUID_MODEL + R"(": "Assets/Models/Hero2.fbx" } })");
		if (!wrote) { ReportT18(results, name, false, "試験用のマニフェストを書けない: " + root.string()); return; }

		const bool loaded = aq::res::AssetManifest::LoadFromFile(first.string());
		const std::string guidModel(T18_GUID_MODEL);
		ReportT18(results, name + " LoadFromFile", loaded, loaded ? std::string() : "false を返した");
		ReportT18(results, name + " GUID", aq::res::ResolveAssetReference(guidModel) == "Assets/Models/Hero.fbx"
			&& aq::res::AssetManifest::FindPath(guidModel) == "Assets/Models/Hero.fbx", aq::res::ResolveAssetReference(guidModel));
		ReportT18(results, name + " \"<guid>#Idle\"", aq::res::ResolveAssetReference(guidModel + "#Idle") == "Assets/Models/Hero.fbx#Idle",
			aq::res::ResolveAssetReference(guidModel + "#Idle"));
		ReportT18(results, name + " パスはそのまま", aq::res::ResolveAssetReference("Assets/Textures/a.png") == "Assets/Textures/a.png"
			&& aq::res::ResolveAssetReference("") == "", aq::res::ResolveAssetReference("Assets/Textures/a.png"));
		// 表に無い GUID はそのまま返る(警告は GUID ごとに 1 回。2 回目も同じ値)
		const std::string missing(T18_GUID_MISSING);
		const bool missingPassed = aq::res::ResolveAssetReference(missing) == missing && aq::res::ResolveAssetReference(missing) == missing
			&& aq::res::ResolveAssetReference(missing + "#Idle") == missing + "#Idle" && aq::res::AssetManifest::FindPath(missing).empty();
		ReportT18(results, name + " 表に無い GUID はそのまま", missingPassed, aq::res::ResolveAssetReference(missing));
		ReportT18(results, name + " 不正な項目は読み飛ばす", aq::res::AssetManifest::FindPath(T18_GUID_INNER).empty()
			&& aq::res::AssetManifest::FindPath("NotAGuid").empty() && aq::res::AssetManifest::FindPath(T18_GUID_BOX) == "Assets/Prefabs/Box.prefab.json",
			"Inner: " + aq::res::AssetManifest::FindPath(T18_GUID_INNER));

		// 別のファイルで差し替える(前の表の項目は残らない)
		const bool reloaded = aq::res::AssetManifest::LoadFromFile(second.string());
		ReportT18(results, name + " LoadFromFile で差し替わる", reloaded && aq::res::ResolveAssetReference(guidModel) == "Assets/Models/Hero2.fbx"
			&& aq::res::AssetManifest::FindPath(T18_GUID_BOX).empty(), aq::res::ResolveAssetReference(guidModel));

		// 読めないファイルは false で、表は空になる
		const bool missingFile = aq::res::AssetManifest::LoadFromFile((root / "NoSuchManifest.json").string());
		ReportT18(results, name + " 読めないファイルは空の表", !missingFile && aq::res::AssetManifest::FindPath(guidModel).empty(),
			missingFile ? "true を返した" : aq::res::AssetManifest::FindPath(guidModel));

		// Reload は既定のマニフェスト(Assets/AssetManifest.json)を読み直す。試験の GUID はそこに無い
		aq::res::AssetManifest::LoadFromFile(first.string());
		aq::res::AssetManifest::Reload();
		ReportT18(results, name + " Reload で既定のマニフェストに戻る", aq::res::AssetManifest::FindPath(guidModel) != "Assets/Models/Hero.fbx",
			aq::res::AssetManifest::FindPath(guidModel));
	}


	/**
	 * T18 (a) ResourceManager::Load / Unload: 同じアセットを GUID とパスで呼んでもキャッシュは 1 つ(キーは解決後のパス)。
	 * 画面無しで読める ParticleSystemData(.particle は JSON。GPU を使わない)を使い、ここだけ ResourceManager と ThreadPool を作る
	 */
	void RunAssetGuidResourceTest(TestResults& results, const std::filesystem::path& root)
	{
		const std::string name = "T18 (a) ResourceManager";
		const std::string particlePath = root.generic_string() + "/Particles/Spark.particle";
		const std::filesystem::path manifest = root / "ResourceManifest.json";
		if (!WriteT18File(particlePath, R"({ "version": 1, "name": "T18", "emitters": [ {} ] })")
			|| !WriteT18File(manifest, std::string(R"({ "version": 1, "assets": { ")") + T18_GUID_PARTICLE + R"(": ")" + particlePath + R"(" } })")
			|| !aq::res::AssetManifest::LoadFromFile(manifest.string())) {
			ReportT18(results, name, false, "試験用のファイルを書けない: " + root.string());
			return;
		}

		using aq::res::ResourceManager;
		aq::util::ThreadPool::Initialize(2);
		ResourceManager::Initialize();
		ResourceManager::RegisterBank<aq::res::ParticleSystemData, aq::res::TResourceBank<aq::res::ParticleSystemData>>();
		ResourceManager::Reflection<aq::res::ParticleSystemData, aq::res::ParticleLoader>();
		{
			ResourceManager& manager = ResourceManager::Get();
			const auto byGuid = manager.Load<aq::res::ParticleSystemData>(T18_GUID_PARTICLE);
			const auto byPath = manager.Load<aq::res::ParticleSystemData>(particlePath.c_str());
			ReportT18(results, name + " GUID とパスで同じキャッシュ", byGuid && byGuid == byPath, byGuid ? "別の実体" : "null");

			// Unload は Load と同じ NormalizeResourcePath でキーを作るが、読み込み中のエントリは外さない。
			// 読み込みの完了(Finish)には ResourceManager::Update(GraphicsDevice を使う)が要り、画面無しでは
			// 完了させられないので、Unload は試さない(キーが 1 つになることは上の Load で確かめた)
			const auto& reloaded = byPath;

			// 読み込みの完了(Finish)は ResourceManager の破棄が待って行う(Update は GraphicsDevice を使うので呼ばない)
			ResourceManager::Finalize();
			ReportT18(results, name + " GUID で読めた", byGuid && byGuid->IsCompleted() && reloaded && reloaded->IsCompleted(),
				byGuid && byGuid->IsFailed() ? "読み込みに失敗" : "完了していない");
		}
		aq::util::ThreadPool::Finalize();
	}


	/** T18 (a) PrefabSerializer / LevelSerializer の JoinPath: GUID は基準のフォルダに依らずマニフェストのパスで解決する */
	void RunAssetGuidJoinPathTest(TestResults& results, const std::filesystem::path& root)
	{
		const std::string name    = "T18 (a) JoinPath";
		const std::string rootStr = root.generic_string();
		const std::string guidBox(T18_GUID_BOX);
		const std::string guidInner(T18_GUID_INNER);
		const std::string guidSub(T18_GUID_SUB_LEVEL);
		const std::string missing(T18_GUID_MISSING);

		// Box は子 Inner を GUID で参照する(Inner は Box と別のフォルダにあるので、基準のフォルダと結合すると見つからない)。
		// 基準のフォルダ(Elsewhere)には表に無い GUID の名前のファイルを置く(結合されると読めてしまうので、されないことを確かめる)
		const bool wrote =
			WriteT18File(root / "Prefabs" / "Box.prefab.json", R"({ "name": "Box", "components": { "Transform": { "position": [1, 2, 3] } },
				"children": [ { "name": "Inner", "prefab": ")" + guidInner + R"(" } ] })")
			&& WriteT18File(root / "Prefabs" / "Sub" / "Inner.prefab.json", R"({ "name": "Inner", "components": { "Transform": { "position": [4, 5, 6] } } })")
			&& WriteT18File(root / "Levels" / "Sub.level.json", R"({ "name": "Sub", "entities": [] })")
			&& WriteT18File(root / "Elsewhere" / missing, R"({ "name": "Wrong", "components": { "Transform": {} } })")
			&& WriteT18File(root / "JoinManifest.json", R"({ "version": 1, "assets": { ")"
				+ guidBox + R"(": ")" + rootStr + R"(/Prefabs/Box.prefab.json", ")"
				+ guidInner + R"(": ")" + rootStr + R"(/Prefabs/Sub/Inner.prefab.json", ")"
				+ guidSub + R"(": ")" + rootStr + R"(/Levels/Sub.level.json" } })");
		if (!wrote || !aq::res::AssetManifest::LoadFromFile((root / "JoinManifest.json").string())) {
			ReportT18(results, name, false, "試験用のファイルを書けない: " + rootStr);
			return;
		}

		// GUID で参照する Level(基準は関係の無いフォルダ)と、パスで参照する Level(基準は根)
		const JsonValue byGuid = aq::util::JsonParser::ParseString(R"({ "name": "L", "entities": [ { "name": "E", "prefab": ")" + guidBox
			+ R"(" } ], "subLevels": [ { "level": ")" + guidSub + R"(" } ] })");
		const JsonValue byPath = aq::util::JsonParser::ParseString(
			R"({ "name": "L", "entities": [ { "name": "E", "prefab": "Prefabs/Box.prefab.json" } ], "subLevels": [ { "level": "Levels/Sub.level.json" } ] })");
		const std::string otherDir = rootStr + "/Elsewhere/Deep";
		const std::shared_ptr<const aq::level::LevelData> levelByGuid = aq::level::LevelSerializer::FromJson(byGuid, otherDir.c_str());
		const std::shared_ptr<const aq::level::LevelData> levelByPath = aq::level::LevelSerializer::FromJson(byPath, rootStr.c_str());
		if (!levelByGuid || !levelByPath || levelByGuid->entities.size() != 1 || levelByPath->entities.size() != 1) {
			ReportT18(results, name, false, "Level を解決できない");
			return;
		}

		const aq::ecs::PrefabNodeData& guidNode = levelByGuid->entities[0];
		const aq::ecs::PrefabNodeData& pathNode = levelByPath->entities[0];
		const bool innerResolved = guidNode.children.size() == 1 && guidNode.children[0].components.Contains("Transform");
		ReportT18(results, name + " 参照ノードの解決結果がパスと同じ", SamePrefabNode(guidNode, pathNode) && guidNode.components.Contains("Transform") && innerResolved,
			"GUID " + StringifyOneLine(guidNode.components) + " / パス " + StringifyOneLine(pathNode.components));

		const std::string expectedSub = rootStr + "/Levels/Sub.level.json";
		const bool subPassed = levelByGuid->subLevels.size() == 1 && levelByPath->subLevels.size() == 1
			&& levelByGuid->subLevels[0].path == expectedSub && levelByPath->subLevels[0].path == expectedSub;
		ReportT18(results, name + " サブ Level の GUID", subPassed, levelByGuid->subLevels.empty() ? "サブ Level が無い" : levelByGuid->subLevels[0].path);

		// PrefabSerializer::FromJson でも同じ(基準のフォルダに依らない)
		const aq::ecs::Prefab prefabByGuid = aq::ecs::PrefabSerializer::FromJson(
			aq::util::JsonParser::ParseString(R"({ "name": "E", "prefab": ")" + guidBox + R"(" })"), "no/such/dir");
		ReportT18(results, name + " PrefabSerializer::FromJson", prefabByGuid.IsValid() && SamePrefabNode(prefabByGuid.Data()->root, pathNode),
			prefabByGuid.IsValid() ? StringifyOneLine(prefabByGuid.Data()->root.components) : "無効");

		// 表に無い GUID は基準のフォルダと結合しない(同じ名前のファイルが基準のフォルダにあっても読まない)
		const aq::ecs::Prefab prefabMissing = aq::ecs::PrefabSerializer::FromJson(
			aq::util::JsonParser::ParseString(R"({ "name": "M", "prefab": ")" + missing + R"(" })"), (rootStr + "/Elsewhere").c_str());
		ReportT18(results, name + " 表に無い GUID は基準のフォルダと結合しない",
			prefabMissing.IsValid() && !prefabMissing.Data()->root.components.Contains("Transform"),
			prefabMissing.IsValid() ? StringifyOneLine(prefabMissing.Data()->root.components) : "無効");
	}


	/**
	 * T18 (a) AssetDatabase(Editor の AssetDatabase.cpp を直接コンパイルする): 一時フォルダで .meta が作られる・既存の GUID は変わらない・
	 * 孤立した .meta は消さない・重複した GUID はパスの辞書順で後のほうが振り直される・マニフェストが書かれ、内容が変わらなければ書き直さない
	 */
	void RunAssetDatabaseTest(TestResults& results, const std::filesystem::path& tempRoot)
	{
		namespace fs = std::filesystem;
		const std::string name = "T18 (a) AssetDatabase";

		// 根のフォルダ名は Assets でなくてもよい(マニフェストのパスは常に "Assets/" から始まる)
		const fs::path root     = tempRoot / "DbRoot";
		const fs::path manifest = root / editor::AssetDatabase::MANIFEST_NAME;
		if (!WriteT18File(root / "a.txt", "a") || !WriteT18File(root / "Sub" / "b.png", "b") || !WriteT18File(root / ".hidden", "h")) {
			ReportT18(results, name, false, "試験用のファイルを書けない: " + root.string());
			return;
		}

		editor::AssetDatabase database(root.generic_string());
		std::error_code ec;

		// 1 回目: 対象の 2 つに .meta ができる(. で始まる名前・マニフェストは対象外)
		const editor::AssetDatabaseRefreshResult first = database.Refresh(false);
		const std::string guidA = ReadT18MetaGuid(root / "a.txt.meta");
		const std::string guidB = ReadT18MetaGuid(root / "Sub" / "b.png.meta");
		const JsonValue   metaA = ReadT18Json(root / "a.txt.meta");
		ReportT18(results, name + " .meta が作られる", first.createdMetas == 2 && first.reassignedGuids == 0 && first.orphanMetas == 0
			&& aq::res::IsAssetGuid(guidA) && aq::res::IsAssetGuid(guidB) && guidA != guidB && metaA["version"].AsInt(0) == 1
			&& !fs::exists(root / ".hidden.meta", ec) && !fs::exists(manifest.string() + ".meta", ec),
			"created " + std::to_string(first.createdMetas) + " / A " + guidA + " / B " + guidB);
		ReportT18(results, name + " FindGuid / FindPath", database.FindGuid("Assets/a.txt") == guidA && database.FindGuid("Assets/Sub/b.png") == guidB
			&& database.FindPath(guidA) == "Assets/a.txt" && database.FindPath(guidB) == "Assets/Sub/b.png" && database.FindGuid("Assets/none.txt").empty(),
			database.FindPath(guidA) + " / " + database.FindPath(guidB));

		const JsonValue written = ReadT18Json(manifest);
		ReportT18(results, name + " マニフェストが書かれる", first.manifestWritten && written["version"].AsInt(0) == 1
			&& written["assets"].GetObject().size() == 2 && written["assets"][guidA].AsString() == "Assets/a.txt"
			&& written["assets"][guidB].AsString() == "Assets/Sub/b.png", StringifyOneLine(written));

		// 書いたマニフェストを実行時の表として読める
		ReportT18(results, name + " 実行時の表で解決できる", aq::res::AssetManifest::LoadFromFile(manifest.string())
			&& aq::res::ResolveAssetReference(guidA) == "Assets/a.txt", aq::res::ResolveAssetReference(guidA));

		// 2 回目・別の実体: GUID は変わらず、内容が同じなのでマニフェストを書き直さない
		const editor::AssetDatabaseRefreshResult second = database.Refresh(false);
		editor::AssetDatabase                    fresh(root.generic_string());
		const editor::AssetDatabaseRefreshResult third  = fresh.Refresh(false);
		ReportT18(results, name + " 既存の GUID は変わらず、マニフェストを書き直さない",
			second.createdMetas == 0 && !second.manifestWritten && third.createdMetas == 0 && !third.manifestWritten
			&& ReadT18MetaGuid(root / "a.txt.meta") == guidA && fresh.FindGuid("Assets/a.txt") == guidA && fresh.FindGuid("Assets/Sub/b.png") == guidB,
			"2 回目 created " + std::to_string(second.createdMetas) + " written " + std::to_string(second.manifestWritten)
			+ " / 別の実体 created " + std::to_string(third.createdMetas) + " written " + std::to_string(third.manifestWritten));

		// 孤立した .meta は数えるだけで消さない
		WriteT18File(root / "gone.txt.meta", std::string(R"({ "guid": ")") + T18_GUID_ORPHAN + R"(", "version": 1 })");
		const editor::AssetDatabaseRefreshResult orphan = database.Refresh(false);
		ReportT18(results, name + " 孤立した .meta は消さない", orphan.orphanMetas == 1 && fs::exists(root / "gone.txt.meta", ec)
			&& database.FindPath(T18_GUID_ORPHAN).empty(), "orphan " + std::to_string(orphan.orphanMetas));

		// 重複した GUID(.meta を写した)は、パスの辞書順で後のほう(c.txt)が振り直される
		WriteT18File(root / "c.txt", "c");
		fs::copy_file(root / "a.txt.meta", root / "c.txt.meta", fs::copy_options::overwrite_existing, ec);
		const editor::AssetDatabaseRefreshResult duplicate = database.Refresh(false);
		const std::string guidC = ReadT18MetaGuid(root / "c.txt.meta");
		ReportT18(results, name + " 重複した GUID は後のほうを振り直す", duplicate.reassignedGuids == 1 && duplicate.createdMetas == 0
			&& duplicate.manifestWritten && ReadT18MetaGuid(root / "a.txt.meta") == guidA && aq::res::IsAssetGuid(guidC) && guidC != guidA
			&& database.FindGuid("Assets/c.txt") == guidC && database.FindGuid("Assets/a.txt") == guidA,
			"reassigned " + std::to_string(duplicate.reassignedGuids) + " / C " + guidC);

		// Register: その場で 1 つだけ登録する(.meta とマニフェスト)。2 回目は同じ GUID
		WriteT18File(root / "d.txt", "d");
		const std::string guidD      = database.Register("Assets/d.txt", false);
		const std::string guidDAgain = database.Register("Assets/d.txt", false);
		ReportT18(results, name + " Register", aq::res::IsAssetGuid(guidD) && guidDAgain == guidD && ReadT18MetaGuid(root / "d.txt.meta") == guidD
			&& database.FindPath(guidD) == "Assets/d.txt" && ReadT18Json(manifest)["assets"][guidD].AsString() == "Assets/d.txt",
			"GUID " + guidD + " / 2 回目 " + guidDAgain);

		// GenerateGuid
		const std::string generated1 = editor::AssetDatabase::GenerateGuid();
		const std::string generated2 = editor::AssetDatabase::GenerateGuid();
		ReportT18(results, name + " GenerateGuid", aq::res::IsAssetGuid(generated1) && aq::res::IsAssetGuid(generated2) && generated1 != generated2,
			generated1 + " / " + generated2);
	}


	/** T18 (b) の移行の試験データの根(一時フォルダの下。表のパスでは "Assets" になる) */
	static constexpr const char* T18B_ROOT_DIR = "MigrateRoot";

	/** T18 (b) の試験データの先頭のコメント */
	static constexpr const char* T18B_LEVEL_COMMENT  = "// T18 (b) main level";
	static constexpr const char* T18B_PREFAB_COMMENT = "// T18 (b) box prefab";

	/** T18 (b) の登録されていない型の名前 */
	static constexpr const char* T18B_UNKNOWN_TYPE = "T18Unknown";


	/** T18 (b): ファイルをそのまま(バイト列で)読む。読めなければ空 */
	std::string ReadT18Text(const std::filesystem::path& path)
	{
		std::ifstream ifs(path, std::ios::in | std::ios::binary);
		if (!ifs.is_open()) return std::string();
		return std::string((std::istreambuf_iterator<char>(ifs)), std::istreambuf_iterator<char>());
	}


	/** T18 (b): LF を CRLF にする */
	std::string ToCrlfT18(const std::string& text)
	{
		std::string out;
		for (const char c : text) {
			if (c == '\n') out += '\r';
			out += c;
		}
		return out;
	}


	/** T18 (b): 改行がすべて CRLF か(CR の無い LF が無く、CRLF が 1 つ以上ある) */
	bool HasOnlyCrlfT18(const std::string& text)
	{
		bool found = false;
		for (size_t i = 0; i < text.size(); ++i) {
			if (text[i] != '\n') continue;
			if (i == 0 || text[i - 1] != '\r') return false;
			found = true;
		}
		return found;
	}


	/** T18 (b): JSON の中の GUID の参照の文字列を、表のパス(と "#…")に直した写しを返す(コンポーネントの値をパスの文字列として比べる) */
	/** T18 (b): GUID → パスの引き方(試験の AssetDatabase か、実データのマニフェスト) */
	using FindPathT18 = std::function<std::string(const std::string& guid)>;


	JsonValue ResolveGuidStringsT18(const JsonValue& value, const FindPathT18& findPath)
	{
		if (value.IsString()) {
			const std::string& text = value.AsString();
			if (!aq::res::IsAssetGuidReference(text)) return value;
			const size_t      hash = text.find('#');
			const std::string path = findPath(text.substr(0, hash));
			if (path.empty()) return value;
			return JsonValue(path + (hash == std::string::npos ? std::string() : text.substr(hash)));
		}
		if (value.IsArray()) {
			JsonValue out = JsonValue::MakeArray();
			for (const JsonValue& element : value.GetArray()) out.PushBack(ResolveGuidStringsT18(element, findPath));
			return out;
		}
		if (value.IsObject()) {
			JsonValue out = JsonValue::MakeObject();
			for (const auto& [key, element] : value.GetObject()) out.Set(key, ResolveGuidStringsT18(element, findPath));
			return out;
		}
		return value;
	}


	/** T18 (b): 2 つの解決済みのノードが同じか(コンポーネントの GUID はパスに直して比べる) */
	bool SamePrefabNodeT18(const aq::ecs::PrefabNodeData& a, const aq::ecs::PrefabNodeData& b, const FindPathT18& findPath)
	{
		if (a.name != b.name || a.children.size() != b.children.size()) return false;
		if (!JsonEqualsExact(ResolveGuidStringsT18(a.components, findPath), ResolveGuidStringsT18(b.components, findPath))) return false;
		for (size_t i = 0; i < a.children.size(); ++i) {
			if (!SamePrefabNodeT18(a.children[i], b.children[i], findPath)) return false;
		}
		return true;
	}


	/** T18 (b): 2 つの LevelData が同じか(名前・entities・subLevels の path / loadOnStart / インラインを再帰で) */
	bool SameLevelDataT18(const aq::level::LevelData* a, const aq::level::LevelData* b, const FindPathT18& findPath)
	{
		if (a == nullptr || b == nullptr) return a == b;
		if (a->name != b->name || a->entities.size() != b->entities.size() || a->subLevels.size() != b->subLevels.size()) return false;
		for (size_t i = 0; i < a->entities.size(); ++i) {
			if (!SamePrefabNodeT18(a->entities[i], b->entities[i], findPath)) return false;
		}
		for (size_t i = 0; i < a->subLevels.size(); ++i) {
			const aq::level::SubLevelRef& subA = a->subLevels[i];
			const aq::level::SubLevelRef& subB = b->subLevels[i];
			if (subA.path != subB.path || subA.loadOnStart != subB.loadOnStart) return false;
			if (!SameLevelDataT18(subA.inlineData.get(), subB.inlineData.get(), findPath)) return false;
		}
		return true;
	}


	/** 試験の AssetDatabase で引く版 */
	FindPathT18 FindPathOfT18(const editor::AssetDatabase& database)
	{
		return [&database](const std::string& guid) { return database.FindPath(guid); };
	}


	/**
	 * T18 (b) remapAssetRefsPtr(AssetRefRemapVisitor): 登録済みの全型(LevelStream を含む)で、FieldPath + Asset(kind) のキーだけが
	 * 書き換えられ、ほかのキーは変わらない。文字列のキーに試験用のパスを入れた実体で、書き換え関数が値の前に印を付ける
	 */
	void RunAssetRefRemapTest(TestResults& results)
	{
		const std::string name = "T18 (b) remapAssetRefsPtr";

		// FieldPath + Asset(kind) のキー(設計書 E13 の「現状」の 10 コンポーネント・18 フィールド)
		const std::map<std::string, std::vector<std::string>> expectedKeys = {
			{ "StaticMesh",          { "model", "texture" } },
			{ "SkeletalMesh",        { "model", "texture" } },
			{ "Decal",               { "texture" } },
			{ "InstancedStaticMesh", { "mesh", "texture" } },
			{ "Ocean",               { "normalMap1", "normalMap2" } },
			{ "Terrain",             { "heightmap", "layer0", "layer1", "layer2", "splatmap" } },
			{ "ParticleEmitter",     { "particle" } },
			{ "Spawner",             { "prefab" } },
			{ "LevelStream",         { "level" } },
			{ "AudioSource",         { "clip" } },
		};

		const ComponentRegistry& registry = ComponentRegistry::Get();
		std::map<std::string, std::vector<std::string>> actualKeys;
		for (const auto& [type, meta] : registry.GetAll()) {
			if (meta.typeName == nullptr || !meta.serializePtr || !meta.deserializePtr) continue;
			const std::string typeName = meta.typeName;
			if (!meta.remapAssetRefsPtr) {
				// Reflect 化されていない(専用のシリアライズの)Animation だけが持たない
				if (typeName != ANIMATION_TYPE_NAME) ReportT18(results, name + " " + typeName, false, "remapAssetRefsPtr が無い");
				continue;
			}

			// 文字列のキーに試験用のパスを入れる(deserializePtr はロードしない)
			JsonValue defaults;
			{
				AlignedStorage storage(type);
				meta.serializePtr(storage.Get(), defaults);
			}
			JsonValue init = JsonValue::MakeObject();
			for (const auto& [key, value] : defaults.GetObject()) {
				init.Set(key, value.IsString() ? JsonValue("Assets/T18/" + key + ".bin") : value);
			}
			AlignedStorage  storage = MakeInstance(type, meta, &init);
			const JsonValue before  = Serialize(meta, storage);

			int  calls       = 0;
			bool noneKind    = false;
			const aq::ecs::AssetRefRemapFn remap = [&calls, &noneKind](std::string& value, const aq::ecs::AssetKind kind)
				{
					++calls;
					if (kind == aq::ecs::AssetKind::None) noneKind = true;
					value = "remapped:" + value;
					return true;
				};
			const bool      changed = meta.remapAssetRefsPtr(storage.Get(), remap);
			const JsonValue after   = Serialize(meta, storage);

			// 変わったキーは「印 + 前の値」で、ほかのキーは同じ(キーの数も同じ)
			bool        passed = before.GetObject().size() == after.GetObject().size();
			std::string detail;
			std::vector<std::string> changedKeys;
			for (const auto& [key, value] : before.GetObject()) {
				if (!after.Contains(key)) { passed = false; detail += " 消えたキー " + key; continue; }
				if (JsonEqualsExact(value, after[key])) continue;
				changedKeys.push_back(key);
				if (!value.IsString() || !after[key].IsString() || after[key].AsString() != "remapped:" + value.AsString()) {
					passed = false;
					detail += " " + key + " [" + StringifyOneLine(after[key]) + "]";
				}
			}
			std::sort(changedKeys.begin(), changedKeys.end());
			passed = passed && static_cast<int>(changedKeys.size()) == calls && changed == (calls > 0) && !noneKind;
			ReportT18(results, name + " " + typeName, passed,
				"書き換え " + std::to_string(calls) + " 回 / 変わったキー " + std::to_string(changedKeys.size()) + detail);
			actualKeys[typeName] = changedKeys;
		}

		// 書き換えられたキーが FieldPath + Asset(kind) のキーと一致する(LevelStream を含む)
		for (const auto& [typeName, keys] : expectedKeys) {
			const auto found = actualKeys.find(typeName);
			std::string actual;
			if (found != actualKeys.end()) {
				for (const std::string& key : found->second) actual += " " + key;
			}
			ReportT18(results, name + " " + typeName + " のパスのキー", found != actualKeys.end() && found->second == keys,
				found == actualKeys.end() ? "remapAssetRefsPtr を試せない" : "実際:" + actual);
		}
		// 期待の表に無い型は、パスのキーを持たない
		for (const auto& [typeName, keys] : actualKeys) {
			if (expectedKeys.count(typeName) > 0 || keys.empty()) continue;
			ReportT18(results, name + " " + typeName + " に想定外のパスのキー", false, keys.front());
		}
	}


	/**
	 * T18 (b) 移行(Editor の AssetMigration.cpp を直接コンパイルする): 一時フォルダの Level / Prefab を移行し、
	 * 直せるものだけが GUID になる・移行後の JSON を逆変換して作った LevelData が移行前と同じ・先頭のコメントと改行が残る・
	 * BOM 付きは移行しない・登録されていない型とパス以外のキーはそのまま
	 */
	void RunAssetMigrationTest(TestResults& results, const std::filesystem::path& tempRoot)
	{
		namespace fs = std::filesystem;
		const std::string name    = "T18 (b) AssetMigration";
		const fs::path    root    = tempRoot / T18B_ROOT_DIR;
		const std::string rootStr = root.generic_string();

		const std::string mainText = std::string(T18B_LEVEL_COMMENT) + R"(
{ "name": "Main",
  "entities": [
    { "name": "Hero", "components": {
        "Transform": { "position": [0, 0, 0] },
        "SkeletalMesh": { "model": "Assets/Models/Hero.fbx", "texture": "Assets/Textures/Missing.png" },
        "Animation": { "clips": [ { "name": "Idle", "path": "Assets/Models/Hero.fbx#Idle" }, { "name": "Run", "path": "Assets/Animations/Run.tka" } ] },
        ")" + T18B_UNKNOWN_TYPE + R"(": { "model": "Assets/Models/Hero.fbx" } } },
    { "name": "BoxRef", "prefab": "../Prefabs/Box.prefab.json",
      "overrides": { "components": { "AudioSource": { "clip": "Assets/Audio/Hit.wav" } },
                     "children": [ { "name": "Added", "prefab": "../Prefabs/Sub/Inner.prefab.json" } ] } },
    { "name": "Broken", "prefab": "../Prefabs/Nope.prefab.json" }
  ],
  "subLevels": [
    { "level": "Sub.level.json", "loadOnStart": false },
    { "level": { "name": "Inline", "entities": [ { "name": "InlineBox", "prefab": "../Prefabs/Box.prefab.json" } ] } }
  ] }
)";
		const std::string boxText = std::string(T18B_PREFAB_COMMENT) + R"(
{ "name": "Box", "components": { "Transform": { "position": [1, 2, 3] }, "AudioSource": { "clip": "Assets/Audio/Hit.wav" } },
  "children": [ { "name": "Inner", "prefab": "Sub/Inner.prefab.json" } ] }
)";
		const std::string innerText = R"({ "name": "Inner", "components": { "Transform": { "position": [4, 5, 6] } } })";
		const std::string subText   = R"({ "name": "Sub", "entities": [] })";
		const std::string bomText   = std::string("\xEF\xBB\xBF") + R"({ "name": "Bom", "entities": [ { "name": "E", "prefab": "../Prefabs/Box.prefab.json" } ] })";
		const std::string mainCrlf  = ToCrlfT18(mainText);

		const bool wrote = WriteT18File(root / "Models" / "Hero.fbx", "fbx")
			&& WriteT18File(root / "Animations" / "Run.tka", "tka")
			&& WriteT18File(root / "Audio" / "Hit.wav", "wav")
			&& WriteT18File(root / "Levels" / "Main.level.json", mainCrlf)
			&& WriteT18File(root / "Levels" / "Sub.level.json", subText)
			&& WriteT18File(root / "Levels" / "Bom.level.json", bomText)
			&& WriteT18File(root / "Prefabs" / "Box.prefab.json", boxText)
			&& WriteT18File(root / "Prefabs" / "Sub" / "Inner.prefab.json", innerText);
		if (!wrote) { ReportT18(results, name, false, "試験用のファイルを書けない: " + rootStr); return; }

		editor::AssetDatabase database(rootStr);
		database.Refresh(false);
		const std::string guidHero  = database.FindGuid("Assets/Models/Hero.fbx");
		const std::string guidRun   = database.FindGuid("Assets/Animations/Run.tka");
		const std::string guidHit   = database.FindGuid("Assets/Audio/Hit.wav");
		const std::string guidBox   = database.FindGuid("Assets/Prefabs/Box.prefab.json");
		const std::string guidInner = database.FindGuid("Assets/Prefabs/Sub/Inner.prefab.json");
		const std::string guidSub   = database.FindGuid("Assets/Levels/Sub.level.json");
		if (guidHero.empty() || guidRun.empty() || guidHit.empty() || guidBox.empty() || guidInner.empty() || guidSub.empty()) {
			ReportT18(results, name, false, "試験用のアセットに GUID が無い");
			return;
		}

		// 移行前の解決結果(ファイルはまだパスのまま)
		const std::string levelsDir  = rootStr + "/Levels";
		const std::string prefabsDir = rootStr + "/Prefabs";
		const JsonValue   mainBefore = aq::util::JsonParser::ParseString(mainCrlf);
		const JsonValue   boxBefore  = aq::util::JsonParser::ParseString(boxText);
		const std::shared_ptr<const aq::level::LevelData> levelBefore  = aq::level::LevelSerializer::FromJson(mainBefore, levelsDir.c_str());
		const aq::ecs::Prefab                             prefabBefore = aq::ecs::PrefabSerializer::FromJson(boxBefore, prefabsDir.c_str());

		// 移行
		const auto findGuid = [&database](const std::string& path) { return database.FindGuid(path); };
		const editor::AssetMigrationResult result = editor::AssetMigration::MigrateFolder(rootStr, findGuid);
		editor::AssetMigration::LogResult(result);

		const auto findFile = [&result](const std::string& suffix) -> const editor::AssetMigrationFileResult*
			{
				for (const editor::AssetMigrationFileResult& file : result.files) {
					if (file.path.size() >= suffix.size() && file.path.compare(file.path.size() - suffix.size(), suffix.size(), suffix) == 0) return &file;
				}
				return nullptr;
			};
		const editor::AssetMigrationFileResult* mainResult  = findFile("/Levels/Main.level.json");
		const editor::AssetMigrationFileResult* subResult   = findFile("/Levels/Sub.level.json");
		const editor::AssetMigrationFileResult* bomResult   = findFile("/Levels/Bom.level.json");
		const editor::AssetMigrationFileResult* boxResult   = findFile("/Prefabs/Box.prefab.json");
		const editor::AssetMigrationFileResult* innerResult = findFile("/Prefabs/Sub/Inner.prefab.json");
		ReportT18(results, name + " 対象のファイル", result.files.size() == 5 && mainResult && subResult && bomResult && boxResult && innerResult,
			std::to_string(result.files.size()) + " ファイル");
		if (!mainResult || !subResult || !bomResult || !boxResult || !innerResult) return;

		// Main: 直せる 8 つ(SkeletalMesh の model・クリップ 2・参照ノード・override のコンポーネント・足した子・サブ Level・インラインの参照ノード)
		// が GUID になり、壊れた 2 つ(テクスチャ・Prefab)は残って報告される
		const std::vector<std::string> expectedUnresolved = { "Assets/Textures/Missing.png", "../Prefabs/Nope.prefab.json" };
		std::vector<std::string> unresolved = mainResult->unresolved;
		std::sort(unresolved.begin(), unresolved.end());
		std::vector<std::string> expectedSorted = expectedUnresolved;
		std::sort(expectedSorted.begin(), expectedSorted.end());
		ReportT18(results, name + " Main の件数", mainResult->written && !mainResult->failed && mainResult->converted == 8 && unresolved == expectedSorted,
			"converted " + std::to_string(mainResult->converted) + " / unresolved " + std::to_string(mainResult->unresolved.size()));

		const std::string mainAfterText = ReadT18Text(root / "Levels" / "Main.level.json");
		const JsonValue   mainAfter     = aq::util::JsonParser::ParseString(mainAfterText);
		const JsonValue&  hero          = mainAfter["entities"][0]["components"];
		const JsonValue&  boxRef        = mainAfter["entities"][1];
		const bool componentsPassed =
			hero["SkeletalMesh"]["model"].AsString() == guidHero
			&& hero["SkeletalMesh"]["texture"].AsString() == "Assets/Textures/Missing.png"
			&& hero["SkeletalMesh"].GetObject().size() == 2   // 既定値のキーは増えない
			&& JsonEqualsExact(hero["Transform"], mainBefore["entities"][0]["components"]["Transform"])
			&& JsonEqualsExact(hero[T18B_UNKNOWN_TYPE], mainBefore["entities"][0]["components"][T18B_UNKNOWN_TYPE])
			&& boxRef["overrides"]["components"]["AudioSource"]["clip"].AsString() == guidHit
			&& boxRef["overrides"]["components"]["AudioSource"].GetObject().size() == 1;   // override の部分的な JSON のまま
		ReportT18(results, name + " コンポーネントのパスのフィールド", componentsPassed, StringifyOneLine(hero));
		const JsonValue& clips = hero["Animation"]["clips"];
		ReportT18(results, name + " Animation のクリップ", clips.Size() == 2 && clips[0]["path"].AsString() == guidHero + "#Idle"
			&& clips[1]["path"].AsString() == guidRun && clips[0]["name"].AsString() == "Idle", StringifyOneLine(clips));
		ReportT18(results, name + " 参照ノード・足した子・壊れた参照", boxRef["prefab"].AsString() == guidBox
			&& boxRef["overrides"]["children"][0]["prefab"].AsString() == guidInner
			&& mainAfter["entities"][2]["prefab"].AsString() == "../Prefabs/Nope.prefab.json", StringifyOneLine(boxRef));
		const JsonValue& subLevels = mainAfter["subLevels"];
		ReportT18(results, name + " サブ Level", subLevels[0]["level"].AsString() == guidSub && !subLevels[0]["loadOnStart"].AsBool(true)
			&& subLevels[1]["level"]["entities"][0]["prefab"].AsString() == guidBox, StringifyOneLine(subLevels));

		// Box(Prefab): コンポーネントと子の参照が GUID に
		const JsonValue boxAfter = ReadT18Json(root / "Prefabs" / "Box.prefab.json");
		ReportT18(results, name + " Prefab", boxResult->written && boxResult->converted == 2 && boxResult->unresolved.empty()
			&& boxAfter["components"]["AudioSource"]["clip"].AsString() == guidHit && boxAfter["children"][0]["prefab"].AsString() == guidInner,
			"converted " + std::to_string(boxResult->converted));

		// 直すものが無いファイルは書かない
		ReportT18(results, name + " 直すものが無いファイルは書かない", !subResult->written && !innerResult->written
			&& ReadT18Text(root / "Levels" / "Sub.level.json") == subText && ReadT18Text(root / "Prefabs" / "Sub" / "Inner.prefab.json") == innerText, "");

		// BOM 付きは移行せず、報告される
		ReportT18(results, name + " BOM 付きは移行しない", bomResult->skippedBom && !bomResult->written && result.SkippedBomCount() == 1
			&& ReadT18Text(root / "Levels" / "Bom.level.json") == bomText, "skippedBom " + std::to_string(bomResult->skippedBom));

		// 先頭のコメントと改行(Main は CRLF、Box は LF)が残る
		const std::string boxAfterText = ReadT18Text(root / "Prefabs" / "Box.prefab.json");
		ReportT18(results, name + " CRLF と先頭のコメント", mainAfterText.rfind(std::string(T18B_LEVEL_COMMENT) + "\r\n", 0) == 0 && HasOnlyCrlfT18(mainAfterText),
			mainAfterText.substr(0, 40));
		ReportT18(results, name + " LF と先頭のコメント", boxAfterText.rfind(std::string(T18B_PREFAB_COMMENT) + "\n", 0) == 0
			&& boxAfterText.find('\r') == std::string::npos, boxAfterText.substr(0, 40));

		// 同値性: 移行後の JSON を同じ RemapReferences で GUID → パスに戻し、作った LevelData が移行前と同じ。
		// ディスクの Box も移行済み(子が GUID)なので、試験の表(絶対パス)を実行時のマニフェストにして解決させる
		{
			std::string absManifest = ReadT18Text(root / editor::AssetDatabase::MANIFEST_NAME);
			for (size_t pos = absManifest.find("\"Assets/"); pos != std::string::npos; pos = absManifest.find("\"Assets/", pos + 1)) {
				absManifest.replace(pos + 1, std::char_traits<char>::length("Assets"), rootStr);
			}
			const fs::path absManifestPath = tempRoot / "MigrateAbsManifest.json";
			if (!WriteT18File(absManifestPath, absManifest) || !aq::res::AssetManifest::LoadFromFile(absManifestPath.string())) {
				ReportT18(results, name + " 同値性", false, "試験の表を読めない");
				return;
			}
		}
		const auto findPath = [&database](const std::string& guid) { return database.FindPath(guid); };

		JsonValue mainReversed = mainAfter;
		const int mainBack = editor::AssetMigration::RemapReferences(mainReversed, editor::AssetMigration::MakeToPathReplacer("Assets/Levels", findPath));
		ReportT18(results, name + " 逆変換で元の JSON に戻る(Level)", mainBack == 8 && JsonEqualsExact(mainReversed, mainBefore),
			"戻した数 " + std::to_string(mainBack));
		const std::shared_ptr<const aq::level::LevelData> levelAfter = aq::level::LevelSerializer::FromJson(mainReversed, levelsDir.c_str());
		ReportT18(results, name + " 同値性(LevelData)", levelBefore && levelAfter && levelBefore->entities.size() == 3
			&& SameLevelDataT18(levelBefore.get(), levelAfter.get(), FindPathOfT18(database)), levelAfter ? "違う" : "解決できない");

		JsonValue boxReversed = boxAfter;
		const int boxBack = editor::AssetMigration::RemapReferences(boxReversed, editor::AssetMigration::MakeToPathReplacer("Assets/Prefabs", findPath));
		const aq::ecs::Prefab prefabAfter = aq::ecs::PrefabSerializer::FromJson(boxReversed, prefabsDir.c_str());
		ReportT18(results, name + " 同値性(Prefab)", boxBack == 2 && JsonEqualsExact(boxReversed, boxBefore) && prefabBefore.IsValid() && prefabAfter.IsValid()
			&& SamePrefabNodeT18(prefabBefore.Data()->root, prefabAfter.Data()->root, FindPathOfT18(database)), "戻した数 " + std::to_string(boxBack));

		// もう一度移行しても何も書かない(GUID は触れない。直せないものは同じく報告)
		const editor::AssetMigrationResult again = editor::AssetMigration::MigrateFolder(rootStr, findGuid);
		ReportT18(results, name + " 2 回目は何も書かない", again.WrittenCount() == 0 && again.ConvertedCount() == 0 && again.UnresolvedCount() == 2
			&& again.FailedCount() == 0, "written " + std::to_string(again.WrittenCount()) + " / unresolved " + std::to_string(again.UnresolvedCount()));
	}


	/**
	 * T18 (b) 実データの移行(--assets があるとき): --assets の .level.json / .prefab.json を一時フォルダへ写して移行し、
	 * 移行前と移行後の JSON を実データのマニフェスト(--assets の AssetManifest.json)で解決した LevelData / Prefab が同じこと。
	 * --assets のファイルは書き換えない。直せない参照は件数と値を出す(実データの壊れた参照は FAIL にしない)
	 */
	void RunAssetMigrationRealDataTest(TestResults& results, const std::filesystem::path& tempRoot, const std::string& assetsPath)
	{
		namespace fs = std::filesystem;
		const std::string name = "T18 (b) 実データの移行";
		if (assetsPath.empty()) {
			std::printf("        %s: --assets が無いので行わない\n", name.c_str());
			return;
		}

		std::error_code ec;
		const fs::path source   = fs::absolute(fs::path(assetsPath), ec);
		const fs::path manifest = source / editor::AssetDatabase::MANIFEST_NAME;
		if (!aq::res::AssetManifest::LoadFromFile(manifest.string())) {
			ReportT18(results, name, false, "実データのマニフェストを読めない: " + manifest.generic_string());
			return;
		}

		// 写す(Level と Prefab だけ。フォルダの形は保つ)
		const fs::path copyRoot = tempRoot / "RealAssets";
		std::vector<std::string> relatives;
		for (fs::recursive_directory_iterator it(source, ec), end; !ec && it != end; it.increment(ec)) {
			const std::string fileName = it->path().filename().string();
			if (!it->is_regular_file()) continue;
			const bool isTarget = (fileName.size() > 11 && fileName.compare(fileName.size() - 11, 11, ".level.json") == 0)
			                   || (fileName.size() > 12 && fileName.compare(fileName.size() - 12, 12, ".prefab.json") == 0);
			if (!isTarget) continue;
			const std::string relative = fs::relative(it->path(), source).generic_string();
			fs::create_directories((copyRoot / relative).parent_path(), ec);
			fs::copy_file(it->path(), copyRoot / relative, fs::copy_options::overwrite_existing, ec);
			relatives.push_back(relative);
		}
		std::sort(relatives.begin(), relatives.end());
		std::vector<std::string> sourceTexts;
		for (const std::string& relative : relatives) sourceTexts.push_back(ReadT18Text(source / relative));

		const FindPathT18 findPath = [](const std::string& guid) { return aq::res::AssetManifest::FindPath(guid); };
		const editor::AssetMigrationResult migrated = editor::AssetMigration::MigrateFolder(copyRoot.generic_string(),
			[](const std::string& path) { return aq::res::AssetManifest::FindGuid(path); });
		ReportT18(results, name + " 失敗・BOM が無い", migrated.FailedCount() == 0 && migrated.SkippedBomCount() == 0 && migrated.files.size() == relatives.size(),
			"files " + std::to_string(migrated.files.size()) + " / failed " + std::to_string(migrated.FailedCount()));
		std::printf("        %s: %zu ファイル、GUID に直した参照 %d、書いたファイル %d、直せない参照 %d\n", name.c_str(),
			relatives.size(), migrated.ConvertedCount(), migrated.WrittenCount(), migrated.UnresolvedCount());
		for (const editor::AssetMigrationFileResult& file : migrated.files) {
			for (const std::string& value : file.unresolved) {
				std::printf("          直せない: %s: %s\n", file.path.c_str(), value.c_str());
			}
		}

		// 移行前と移行後を、同じ基準フォルダ("Assets/<フォルダ>")で解決して比べる
		for (const std::string& relative : relatives) {
			const size_t      slash   = relative.find_last_of('/');
			const std::string baseDir = (slash == std::string::npos) ? std::string("Assets") : "Assets/" + relative.substr(0, slash);
			const JsonValue   before  = ReadT18Json(source / relative);
			const JsonValue   after   = ReadT18Json(copyRoot / relative);
			const std::string label   = name + " 同値性 " + relative;
			if (relative.find(".prefab.json") != std::string::npos) {
				const aq::ecs::Prefab prefabBefore = aq::ecs::PrefabSerializer::FromJson(before, baseDir.c_str());
				const aq::ecs::Prefab prefabAfter  = aq::ecs::PrefabSerializer::FromJson(after, baseDir.c_str());
				ReportT18(results, label, prefabBefore.IsValid() && prefabAfter.IsValid()
					&& SamePrefabNodeT18(prefabBefore.Data()->root, prefabAfter.Data()->root, findPath), "違う");
			} else {
				const std::shared_ptr<const aq::level::LevelData> levelBefore = aq::level::LevelSerializer::FromJson(before, baseDir.c_str());
				const std::shared_ptr<const aq::level::LevelData> levelAfter  = aq::level::LevelSerializer::FromJson(after, baseDir.c_str());
				ReportT18(results, label, levelBefore && levelAfter && SameLevelDataT18(levelBefore.get(), levelAfter.get(), findPath),
					levelBefore && levelAfter ? "違う" : "解決できない");
			}
		}

		// 元のファイルは書き換えていない(写しだけを移行した)
		bool sourceUnchanged = true;
		for (size_t i = 0; i < relatives.size(); ++i) {
			sourceUnchanged = sourceUnchanged && ReadT18Text(source / relatives[i]) == sourceTexts[i];
		}
		ReportT18(results, name + " --assets は変わらない", sourceUnchanged, "");
	}


#ifdef AQ_DEBUG_IMGUI
	/** T18 (b) PrefabAuthoring: 参照は GUID があれば GUID(MakeReference)、GUID の参照は付け替えない(RebaseReference) */
	void RunAssetGuidAuthoringTest(TestResults& results)
	{
		const std::string name = "T18 (b) PrefabAuthoring";
		const std::string guid(T18_GUID_BOX);
		ReportT18(results, name + " MakeReference GUID", editor::PrefabAuthoring::MakeReference("Assets/Levels", "Assets/Prefabs/X.prefab.json", guid) == guid,
			editor::PrefabAuthoring::MakeReference("Assets/Levels", "Assets/Prefabs/X.prefab.json", guid));
		ReportT18(results, name + " MakeReference パス", editor::PrefabAuthoring::MakeReference("Assets/Levels", "Assets/Prefabs/X.prefab.json", "")
			== "../Prefabs/X.prefab.json", editor::PrefabAuthoring::MakeReference("Assets/Levels", "Assets/Prefabs/X.prefab.json", ""));
		ReportT18(results, name + " RebaseReference は GUID を付け替えない",
			editor::PrefabAuthoring::RebaseReference(guid, "Assets/Levels", "Assets/Other") == guid
			&& editor::PrefabAuthoring::RebaseReference(guid + "#x", "Assets/Levels", "Assets/Other") == guid + "#x",
			editor::PrefabAuthoring::RebaseReference(guid, "Assets/Levels", "Assets/Other"));
	}
#endif


	/** T18 (c): path があるか(調べられなければ無い扱い) */
	bool T18Exists(const std::filesystem::path& path)
	{
		std::error_code ec;
		return std::filesystem::exists(path, ec);
	}


	/** T18 (c): 結果の種類が expected か(違えば種類と理由を詳細に出す) */
	void ReportT18Status(TestResults& results, const std::string& testName, const editor::AssetFileOpResult& result,
	                     const editor::AssetFileOpStatus expected, const bool extra)
	{
		ReportT18(results, testName, result.status == expected && extra,
			"status " + std::to_string(static_cast<int>(result.status)) + " (期待 " + std::to_string(static_cast<int>(expected)) + ") " + result.message);
	}


	/**
	 * T18 (c) AssetFileOps(Editor の AssetFileOps.cpp を直接コンパイルする): 一時フォルダで、フォルダ作成・名前の変更・移動・削除が .meta と一緒に動く。
	 * 同名(本体か .meta)・根の外・開いているファイルとそれを含むフォルダ・読み込み中(判定の関数を差し替える)を断る。
	 * .meta の移動に失敗したら本体が元に戻り、戻せなければ Refresh をしない結果になる。名前の変更の後のマニフェストで GUID が新しいパスに解決される
	 */
	void RunAssetFileOpsTest(TestResults& results, const std::filesystem::path& tempRoot)
	{
		namespace fs = std::filesystem;
		using editor::AssetFileOpStatus;
		const std::string name = "T18 (c) AssetFileOps";

		// 根のフォルダ名は Assets でなくてもよい(パスは「根 + '/' + 相対パス」)
		const fs::path    root    = tempRoot / "OpsRoot";
		const std::string rootStr = root.generic_string();
		const bool wrote = WriteT18File(root / "a.txt", "a") && WriteT18File(root / "Sub" / "b.png", "b") && WriteT18File(root / "c.txt", "c")
			&& WriteT18File(root / "e.txt", "e") && WriteT18File(root / "g.txt", "g") && WriteT18File(root / "busy.txt", "busy")
			&& WriteT18File(root / "BusyDir" / "busy.txt", "busy") && WriteT18File(root / "Levels" / "Open.level.json", R"({ "name": "Open", "entities": [] })");
		if (!wrote) { ReportT18(results, name, false, "試験用のファイルを書けない: " + rootStr); return; }

		editor::AssetDatabase database(rootStr);
		database.Refresh(false);
		const std::string guidA = database.FindGuid("Assets/a.txt");

		const editor::AssetFileOps     ops(rootStr);
		std::vector<std::string>       invalidated;
		editor::AssetFileOpsHooks      hooks;
		hooks.invalidate = [&invalidated](const std::string& path)
			{
				invalidated.push_back(path);
			};
		const std::vector<std::string> noOpen;

		// フォルダ作成: "New Folder"、次は "New Folder 1"。根の外には作らない
		{
			const editor::AssetFileOpResult first  = ops.CreateFolder(rootStr);
			const editor::AssetFileOpResult second = ops.CreateFolder(rootStr);
			ReportT18(results, name + " フォルダ作成", first.IsSucceeded() && second.IsSucceeded() && first.changed && first.refreshDatabase
				&& first.newPath == rootStr + "/New Folder" && second.newPath == rootStr + "/New Folder 1"
				&& fs::is_directory(root / "New Folder") && fs::is_directory(root / "New Folder 1"),
				first.newPath + " / " + second.newPath + " " + first.message + second.message);
			ReportT18Status(results, name + " フォルダ作成 根の外は断る", ops.CreateFolder(tempRoot.generic_string()), AssetFileOpStatus::OutsideRoot, true);
		}

		// 名前の変更: 本体と .meta が一緒に動き、GUID は変わらない。古いパスについてキャッシュを消す
		{
			invalidated.clear();
			const editor::AssetFileOpResult renamed = ops.Rename(rootStr + "/a.txt", "a2.txt", noOpen, hooks);
			ReportT18Status(results, name + " 名前の変更", renamed, AssetFileOpStatus::Succeeded,
				renamed.newPath == rootStr + "/a2.txt" && renamed.changed && renamed.refreshDatabase
				&& !T18Exists(root / "a.txt") && !T18Exists(root / "a.txt.meta") && T18Exists(root / "a2.txt")
				&& ReadT18MetaGuid(root / "a2.txt.meta") == guidA && aq::res::IsAssetGuid(guidA)
				&& invalidated.size() == 1 && invalidated[0] == rootStr + "/a.txt");

			// Refresh の後のマニフェストで、GUID が新しいパスに解決される
			const editor::AssetDatabaseRefreshResult refreshed = database.Refresh(false);
			const bool loaded = aq::res::AssetManifest::LoadFromFile((root / editor::AssetDatabase::MANIFEST_NAME).string());
			ReportT18(results, name + " 名前の変更の後も GUID が新しいパスに解決される", loaded && refreshed.createdMetas == 0
				&& database.FindGuid("Assets/a2.txt") == guidA && aq::res::ResolveAssetReference(guidA) == "Assets/a2.txt",
				aq::res::ResolveAssetReference(guidA));

			// 拡張子の変更・使えない名前は断る
			const bool unchanged = T18Exists(root / "a2.txt");
			ReportT18Status(results, name + " 拡張子は変えられない", ops.Rename(rootStr + "/a2.txt", "a2.png", noOpen, hooks), AssetFileOpStatus::InvalidName, unchanged);
			ReportT18Status(results, name + " 区切り文字の名前は断る", ops.Rename(rootStr + "/a2.txt", "x/y.txt", noOpen, hooks), AssetFileOpStatus::InvalidName, true);
			ReportT18Status(results, name + " '.' で始まる名前は断る", ops.Rename(rootStr + "/a2.txt", ".a2.txt", noOpen, hooks), AssetFileOpStatus::InvalidName, true);
			ReportT18Status(results, name + " .meta の名前は断る", ops.Rename(rootStr + "/a2.txt", "a2.txt.meta", noOpen, hooks), AssetFileOpStatus::InvalidName, true);

			// 同じ名前(本体か .meta)があれば断る
			WriteT18File(root / "d.txt.meta", std::string(R"({ "guid": ")") + T18_GUID_ORPHAN + R"(", "version": 1 })");
			ReportT18Status(results, name + " 同名の本体は断る", ops.Rename(rootStr + "/a2.txt", "c.txt", noOpen, hooks), AssetFileOpStatus::AlreadyExists,
				T18Exists(root / "a2.txt") && ReadT18Json(root / "c.txt.meta")["guid"].IsString());
			ReportT18Status(results, name + " 同名の .meta は断る", ops.Rename(rootStr + "/a2.txt", "d.txt", noOpen, hooks), AssetFileOpStatus::AlreadyExists,
				T18Exists(root / "a2.txt") && !T18Exists(root / "d.txt"));
			std::error_code ec;
			fs::remove(root / "d.txt.meta", ec);
		}

		// 移動: 本体と .meta をフォルダへ。根の外・'..' は断る
		{
			const editor::AssetFileOpResult moved = ops.Move(rootStr + "/a2.txt", rootStr + "/Sub", noOpen, hooks);
			ReportT18Status(results, name + " 移動", moved, AssetFileOpStatus::Succeeded, moved.newPath == rootStr + "/Sub/a2.txt"
				&& T18Exists(root / "Sub" / "a2.txt") && T18Exists(root / "Sub" / "a2.txt.meta") && !T18Exists(root / "a2.txt") && !T18Exists(root / "a2.txt.meta"));
			ReportT18Status(results, name + " 根の外へは移さない", ops.Move(rootStr + "/c.txt", tempRoot.generic_string(), noOpen, hooks),
				AssetFileOpStatus::OutsideRoot, T18Exists(root / "c.txt"));
			ReportT18Status(results, name + " '..' で根の外へは移さない", ops.Move(rootStr + "/c.txt", rootStr + "/../Outside", noOpen, hooks),
				AssetFileOpStatus::OutsideRoot, T18Exists(root / "c.txt"));
			WriteT18File(root / "New Folder 1" / "a2.txt", "other");
			ReportT18Status(results, name + " 移す先に同名があれば断る", ops.Move(rootStr + "/Sub/a2.txt", rootStr + "/New Folder 1", noOpen, hooks),
				AssetFileOpStatus::AlreadyExists, T18Exists(root / "Sub" / "a2.txt") && T18Exists(root / "Sub" / "a2.txt.meta"));
		}

		// フォルダの名前の変更・移動(中身と .meta ごと)。中のすべてのファイルのキャッシュを消す。自分の中へは移さない
		{
			invalidated.clear();
			const editor::AssetFileOpResult renamed = ops.Rename(rootStr + "/Sub", "Sub2", noOpen, hooks);
			std::sort(invalidated.begin(), invalidated.end());
			ReportT18Status(results, name + " フォルダの名前の変更", renamed, AssetFileOpStatus::Succeeded,
				T18Exists(root / "Sub2" / "b.png") && T18Exists(root / "Sub2" / "b.png.meta") && T18Exists(root / "Sub2" / "a2.txt.meta") && !T18Exists(root / "Sub")
				&& invalidated.size() == 2 && invalidated[0] == rootStr + "/Sub/a2.txt" && invalidated[1] == rootStr + "/Sub/b.png");

			std::error_code ec;
			fs::create_directories(root / "Sub2" / "Inner", ec);
			ReportT18Status(results, name + " フォルダを自分の中へは移さない", ops.Move(rootStr + "/Sub2", rootStr + "/Sub2/Inner", noOpen, hooks),
				AssetFileOpStatus::IntoItself, T18Exists(root / "Sub2"));

			const editor::AssetFileOpResult moved = ops.Move(rootStr + "/Sub2", rootStr + "/New Folder", noOpen, hooks);
			ReportT18Status(results, name + " フォルダの移動", moved, AssetFileOpStatus::Succeeded,
				T18Exists(root / "New Folder" / "Sub2" / "b.png.meta") && T18Exists(root / "New Folder" / "Sub2" / "a2.txt") && !T18Exists(root / "Sub2"));
		}

		// 開いているファイルとそれを含むフォルダへの操作は断る(書き方が違っても同じファイルとみなす)
		{
			const std::string openPath = rootStr + "/Levels/Open.level.json";
			const std::vector<std::string> open      = { openPath };
			const std::vector<std::string> openOther = { rootStr + "/Levels/../Levels/Open.level.json" };
			ReportT18Status(results, name + " 開いているファイルの名前の変更は断る", ops.Rename(openPath, "Renamed.level.json", open, hooks),
				AssetFileOpStatus::OpenFile, T18Exists(root / "Levels" / "Open.level.json"));
			ReportT18Status(results, name + " 開いているファイルを含むフォルダの名前の変更は断る", ops.Rename(rootStr + "/Levels", "Levels2", open, hooks),
				AssetFileOpStatus::OpenFile, T18Exists(root / "Levels"));
			ReportT18Status(results, name + " 開いているファイルを含むフォルダの移動は断る", ops.Move(rootStr + "/Levels", rootStr + "/New Folder", open, hooks),
				AssetFileOpStatus::OpenFile, T18Exists(root / "Levels"));
			ReportT18Status(results, name + " 開いているファイルを含むフォルダの削除は断る", ops.Delete(rootStr + "/Levels", open, hooks),
				AssetFileOpStatus::OpenFile, T18Exists(root / "Levels" / "Open.level.json"));
			ReportT18Status(results, name + " 書き方の違う開いているファイルの削除は断る", ops.Delete(openPath, openOther, hooks),
				AssetFileOpStatus::OpenFile, T18Exists(root / "Levels" / "Open.level.json"));
		}

		// 読み込み中は断る(画面無しでは読み込み中のエントリを終わらせられないので、判定の関数を差し替える)
		{
			editor::AssetFileOpsHooks loadingHooks = hooks;
			loadingHooks.isLoading = [](const std::string& path)
				{
					return path.size() >= 8 && path.compare(path.size() - 8, 8, "busy.txt") == 0;
				};
			ReportT18Status(results, name + " 読み込み中の名前の変更は断る", ops.Rename(rootStr + "/busy.txt", "busy2.txt", noOpen, loadingHooks),
				AssetFileOpStatus::Loading, T18Exists(root / "busy.txt"));
			ReportT18Status(results, name + " 読み込み中の移動は断る", ops.Move(rootStr + "/busy.txt", rootStr + "/New Folder", noOpen, loadingHooks),
				AssetFileOpStatus::Loading, T18Exists(root / "busy.txt"));
			ReportT18Status(results, name + " 読み込み中の削除は断る", ops.Delete(rootStr + "/busy.txt", noOpen, loadingHooks),
				AssetFileOpStatus::Loading, T18Exists(root / "busy.txt"));
			ReportT18Status(results, name + " 読み込み中のファイルを含むフォルダの削除は断る", ops.Delete(rootStr + "/BusyDir", noOpen, loadingHooks),
				AssetFileOpStatus::Loading, T18Exists(root / "BusyDir" / "busy.txt"));
		}

		// .meta の移動に失敗したら本体を元に戻す(本体を移した後に、移す先の .meta の名前をふさいで失敗させる)
		{
			editor::AssetFileOpsHooks blockHooks = hooks;
			blockHooks.beforeMetaMove = [&root]()
				{
					WriteT18File(root / "f.txt.meta" / "block", "x");
				};
			const editor::AssetFileOpResult restored = ops.Rename(rootStr + "/e.txt", "f.txt", noOpen, blockHooks);
			ReportT18Status(results, name + " .meta の失敗で本体が元に戻る", restored, AssetFileOpStatus::Failed,
				!restored.changed && !restored.refreshDatabase && T18Exists(root / "e.txt") && T18Exists(root / "e.txt.meta") && !T18Exists(root / "f.txt"));
			std::error_code ec;
			fs::remove_all(root / "f.txt.meta", ec);

			// 戻すのにも失敗したら(元の場所もふさぐ)、Refresh をしない結果で両方のパスを返す
			blockHooks.beforeMetaMove = [&root]()
				{
					WriteT18File(root / "h.txt.meta" / "block", "x");
					WriteT18File(root / "g.txt" / "block", "x");
				};
			const editor::AssetFileOpResult stuck = ops.Rename(rootStr + "/g.txt", "h.txt", noOpen, blockHooks);
			ReportT18Status(results, name + " 戻せなければ Refresh をしない", stuck, AssetFileOpStatus::RollbackFailed,
				stuck.changed && !stuck.refreshDatabase && stuck.stuckBodyPath == rootStr + "/h.txt" && stuck.stuckMetaPath == rootStr + "/g.txt.meta"
				&& fs::is_regular_file(root / "h.txt", ec) && T18Exists(root / "g.txt.meta"));
			fs::remove_all(root / "h.txt.meta", ec);
			fs::remove_all(root / "g.txt", ec);
			fs::remove(root / "h.txt", ec);
			fs::remove(root / "g.txt.meta", ec);
		}

		// 削除: 本体と .meta を消す。フォルダは中身ごと。消したファイルのキャッシュを消す。根・.meta・マニフェストは消さない
		{
			invalidated.clear();
			const editor::AssetFileOpResult deleted = ops.Delete(rootStr + "/c.txt", noOpen, hooks);
			ReportT18Status(results, name + " 削除", deleted, AssetFileOpStatus::Succeeded, deleted.changed && deleted.refreshDatabase && !deleted.metaLeft
				&& !T18Exists(root / "c.txt") && !T18Exists(root / "c.txt.meta") && invalidated.size() == 1 && invalidated[0] == rootStr + "/c.txt");

			// 開いているファイルが別の所にあっても、関係の無いフォルダは消せる
			invalidated.clear();
			const editor::AssetFileOpResult deletedFolder = ops.Delete(rootStr + "/New Folder", { rootStr + "/Levels/Open.level.json" }, hooks);
			ReportT18Status(results, name + " フォルダの削除", deletedFolder, AssetFileOpStatus::Succeeded,
				!T18Exists(root / "New Folder") && invalidated.size() == 2);

			ReportT18Status(results, name + " 根は消さない", ops.Delete(rootStr, noOpen, hooks), AssetFileOpStatus::InvalidPath, T18Exists(root));
			ReportT18Status(results, name + " .meta は消さない", ops.Delete(rootStr + "/e.txt.meta", noOpen, hooks), AssetFileOpStatus::InvalidPath,
				T18Exists(root / "e.txt.meta"));
			ReportT18Status(results, name + " マニフェストは消さない", ops.Delete(rootStr + "/" + editor::AssetDatabase::MANIFEST_NAME, noOpen, hooks),
				AssetFileOpStatus::InvalidPath, T18Exists(root / editor::AssetDatabase::MANIFEST_NAME));
		}
	}


	/**
	 * T18 (c) AssetFileOps の参照の走査: GUID で参照しているファイル(.level.json / .prefab.json で GUID の文字列を含む)と、
	 * パスで参照しているかもしれないファイル(.json / .particle で "Assets/…" のパスかファイル名を含む。マニフェストは見ない)。
	 * フォルダは中のすべてのファイルについて集める。CollectFiles・ToAssetPath・GetFixedExtension も確かめる
	 */
	void RunAssetReferenceScanTest(TestResults& results, const std::filesystem::path& tempRoot)
	{
		namespace fs = std::filesystem;
		const std::string name = "T18 (c) AssetFileOps 参照の走査";

		const fs::path    root    = tempRoot / "ScanRoot";
		const std::string rootStr = root.generic_string();
		if (!WriteT18File(root / "Models" / "Hero.fbx", "fbx") || !WriteT18File(root / "Models" / "Hero.png", "png")) {
			ReportT18(results, name, false, "試験用のファイルを書けない: " + rootStr);
			return;
		}
		editor::AssetDatabase database(rootStr);
		database.Refresh(false);
		const std::string guidFbx = database.FindGuid("Assets/Models/Hero.fbx");
		const std::string guidPng = database.FindGuid("Assets/Models/Hero.png");

		// 参照するファイル。Level と Prefab は GUID だけを持つ。GUID を含んでも .level.json / .prefab.json でなければ GUID の参照に数えない
		const bool wrote =
			WriteT18File(root / "Levels" / "ByGuid.level.json", R"({ "name": "L", "entities": [ { "name": "E", "components": { "StaticMesh": { "model": ")" + guidFbx + R"(" } } } ] })")
			&& WriteT18File(root / "Prefabs" / "ByGuid.prefab.json", R"({ "name": "P", "components": { "StaticMesh": { "texture": ")" + guidPng + R"(" } } })")
			&& WriteT18File(root / "UI" / "Screen.json", R"({ "image": { "texture": "Assets/Models/Hero.png" } })")
			&& WriteT18File(root / "Fx" / "Spark.particle", R"({ "renderer": { "mesh": "Hero.fbx" } })")
			&& WriteT18File(root / "Other" / "GuidInJson.json", R"({ "id": ")" + guidFbx + R"(" })")
			&& WriteT18File(root / "Other" / "Unrelated.json", R"({ "x": 1 })");
		if (!wrote) { ReportT18(results, name, false, "試験用のファイルを書けない: " + rootStr); return; }
		// 参照するファイルにも .meta を作り、マニフェスト(すべての GUID とパスを持つ)を書き直す
		database.Refresh(false);

		const editor::AssetFileOps ops(rootStr);
		const editor::AssetReferenceScan fileScan = ops.ScanReferences(rootStr + "/Models/Hero.fbx", database);
		ReportT18(results, name + " ファイル", fileScan.guidReferencers == std::vector<std::string>{ rootStr + "/Levels/ByGuid.level.json" }
			&& fileScan.pathReferencers == std::vector<std::string>{ rootStr + "/Fx/Spark.particle" },
			"GUID " + std::to_string(fileScan.guidReferencers.size()) + " / パス " + std::to_string(fileScan.pathReferencers.size()));

		const editor::AssetReferenceScan folderScan = ops.ScanReferences(rootStr + "/Models", database);
		ReportT18(results, name + " フォルダは中のすべて", folderScan.guidReferencers == std::vector<std::string>{ rootStr + "/Levels/ByGuid.level.json", rootStr + "/Prefabs/ByGuid.prefab.json" }
			&& folderScan.pathReferencers == std::vector<std::string>{ rootStr + "/Fx/Spark.particle", rootStr + "/UI/Screen.json" },
			"GUID " + std::to_string(folderScan.guidReferencers.size()) + " / パス " + std::to_string(folderScan.pathReferencers.size()));

		ReportT18(results, name + " CollectFiles", ops.CollectFiles(rootStr + "/Models") == std::vector<std::string>{ rootStr + "/Models/Hero.fbx", rootStr + "/Models/Hero.png" }
			&& ops.CollectFiles(rootStr + "/Models/Hero.fbx") == std::vector<std::string>{ rootStr + "/Models/Hero.fbx" } && ops.CollectFiles(tempRoot.generic_string()).empty(),
			std::to_string(ops.CollectFiles(rootStr + "/Models").size()));
		ReportT18(results, name + " ToAssetPath", ops.ToAssetPath(rootStr + "/Models/Hero.fbx") == "Assets/Models/Hero.fbx" && ops.ToAssetPath(rootStr) == "Assets"
			&& ops.ToAssetPath(tempRoot.generic_string()).empty(), ops.ToAssetPath(rootStr + "/Models/Hero.fbx"));
		ReportT18(results, name + " GetFixedExtension", editor::AssetFileOps::GetFixedExtension("X.prefab.json") == ".prefab.json"
			&& editor::AssetFileOps::GetFixedExtension("X.Level.JSON") == ".Level.JSON" && editor::AssetFileOps::GetFixedExtension("a.txt") == ".txt"
			&& editor::AssetFileOps::GetFixedExtension("noext").empty() && editor::AssetFileOps::GetFixedExtension(".hidden").empty(),
			editor::AssetFileOps::GetFixedExtension("X.prefab.json"));
	}


	/**
	 * T18 (c) 実行時のキャッシュを消す処理(AssetFileOps::MakeEngineHooks): 名前を変えた古いパスに別の内容のファイルを作っても、
	 * PrefabRegistry・LevelRegistry・ResourceManager(パスと "#…" のサブアセット)が古いデータを返さない。
	 * ResourceManager の読み込み中は IsLoadingPath が真で、操作を断る。T18 (a) の ResourceManager の試験と同じく ParticleSystemData を使う
	 */
	void RunAssetFileOpsCacheTest(TestResults& results, const std::filesystem::path& tempRoot)
	{
		namespace fs = std::filesystem;
		using editor::AssetFileOpStatus;
		const std::string name = "T18 (c) AssetFileOps キャッシュ";

		const fs::path    root      = tempRoot / "CacheRoot";
		const std::string rootStr   = root.generic_string();
		const std::string prefabOld = rootStr + "/Prefabs/P.prefab.json";
		const std::string levelOld  = rootStr + "/Levels/L.level.json";
		const std::string particle  = rootStr + "/Particles/Spark.particle";
		if (!WriteT18File(prefabOld, R"({ "name": "Old", "components": {} })") || !WriteT18File(levelOld, R"({ "name": "Old", "entities": [] })")
			|| !WriteT18File(particle, R"({ "version": 1, "name": "T18c", "emitters": [ {} ] })")) {
			ReportT18(results, name, false, "試験用のファイルを書けない: " + rootStr);
			return;
		}

		const editor::AssetFileOps     ops(rootStr);
		const std::vector<std::string> noOpen;

		using aq::res::ResourceManager;
		aq::util::ThreadPool::Initialize(2);
		ResourceManager::Initialize();
		ResourceManager::RegisterBank<aq::res::ParticleSystemData, aq::res::TResourceBank<aq::res::ParticleSystemData>>();
		ResourceManager::Reflection<aq::res::ParticleSystemData, aq::res::ParticleLoader>();
		{
			const editor::AssetFileOpsHooks engineHooks = editor::AssetFileOps::MakeEngineHooks();
			ResourceManager&               manager     = ResourceManager::Get();
			aq::ecs::PrefabRegistry&       prefabs     = aq::ecs::PrefabRegistry::Get();
			aq::level::LevelRegistry&      levels      = aq::level::LevelRegistry::Get();

			// 古いパスで読ませる
			const std::shared_ptr<const aq::ecs::PrefabData> oldPrefab = prefabs.Find(prefabs.Resolve(prefabOld));
			const std::shared_ptr<const aq::level::LevelData> oldLevel = levels.Load(levelOld);
			ReportT18(results, name + " 準備", oldPrefab && oldPrefab->root.name == "Old" && oldLevel && oldLevel->name == "Old", "読めない");

			// ResourceManager はパスと "<path>#Sub"(サブアセットのキー)。読み込み中は本物の IsLoadingPath が真で、操作を断る
			const std::shared_ptr<aq::res::ParticleSystemData> byPath = manager.Load<aq::res::ParticleSystemData>(particle.c_str());
			const std::shared_ptr<aq::res::ParticleSystemData> bySub  = manager.Load<aq::res::ParticleSystemData>((particle + "#Sub").c_str());
			const bool loadingBefore = manager.IsLoadingPath(particle);
			ReportT18Status(results, name + " 読み込み中(IsLoadingPath)は断る", ops.Rename(particle, "Spark2.particle", noOpen, engineHooks),
				AssetFileOpStatus::Loading, loadingBefore && T18Exists(particle));

			// 画面無しでは読み込みを終わらせられない(Finish に GraphicsDevice が要る)ので、状態だけを完了にしてキャッシュを消す処理を試す
			if (byPath) byPath->SetState(aq::res::ResourceBase::ResourceState::Completed);
			if (bySub)  bySub->SetState(aq::res::ResourceBase::ResourceState::Completed);
			ReportT18(results, name + " 完了したら IsLoadingPath は偽", byPath && bySub && !manager.IsLoadingPath(particle), "読み込み中のまま");

			// 名前を変え、古いパスに別の内容のファイルを作る
			const editor::AssetFileOpResult prefabRenamed   = ops.Rename(prefabOld, "Q.prefab.json", noOpen, engineHooks);
			const editor::AssetFileOpResult levelRenamed    = ops.Rename(levelOld, "M.level.json", noOpen, engineHooks);
			const editor::AssetFileOpResult particleRenamed = ops.Rename(particle, "Spark2.particle", noOpen, engineHooks);
			const bool rewrote = WriteT18File(prefabOld, R"({ "name": "New", "components": {} })") && WriteT18File(levelOld, R"({ "name": "New", "entities": [] })")
				&& WriteT18File(particle, R"({ "version": 1, "name": "T18cNew", "emitters": [ {} ] })");
			ReportT18(results, name + " 名前の変更", prefabRenamed.IsSucceeded() && levelRenamed.IsSucceeded() && particleRenamed.IsSucceeded() && rewrote,
				prefabRenamed.message + " / " + levelRenamed.message + " / " + particleRenamed.message);

			// Prefab: Invalidate の後の Resolve は読み直す(古いパスは新しい内容、新しいパスは元の内容)
			const std::shared_ptr<const aq::ecs::PrefabData> newPrefab   = prefabs.Find(prefabs.Resolve(prefabOld));
			const std::shared_ptr<const aq::ecs::PrefabData> movedPrefab = prefabs.Find(prefabs.Resolve(rootStr + "/Prefabs/Q.prefab.json"));
			ReportT18(results, name + " PrefabRegistry", newPrefab && newPrefab->root.name == "New" && movedPrefab && movedPrefab->root.name == "Old",
				newPrefab ? newPrefab->root.name : std::string("null"));

			const std::shared_ptr<const aq::level::LevelData> newLevel   = levels.Load(levelOld);
			const std::shared_ptr<const aq::level::LevelData> movedLevel = levels.Load(rootStr + "/Levels/M.level.json");
			ReportT18(results, name + " LevelRegistry", newLevel && newLevel->name == "New" && movedLevel && movedLevel->name == "Old",
				newLevel ? newLevel->name : std::string("null"));

			// ResourceManager: パスとサブアセットの古いエントリが消え、同じパスの Load は別の実体になる
			const std::shared_ptr<aq::res::ParticleSystemData> reloaded    = manager.Load<aq::res::ParticleSystemData>(particle.c_str());
			const std::shared_ptr<aq::res::ParticleSystemData> reloadedSub = manager.Load<aq::res::ParticleSystemData>((particle + "#Sub").c_str());
			ReportT18(results, name + " ResourceManager(#… のサブアセットを含む)", reloaded && reloaded != byPath && reloadedSub && reloadedSub != bySub,
				reloaded == byPath ? "パスが古い実体" : "サブアセットが古い実体");

			// 試験で入れたエントリを外しておく
			prefabs.Invalidate(prefabOld);
			prefabs.Invalidate(rootStr + "/Prefabs/Q.prefab.json");
			levels.Invalidate(levelOld);
			levels.Invalidate(rootStr + "/Levels/M.level.json");

			// 読み込みの完了(Finish)は ResourceManager の破棄が待って行う
			ResourceManager::Finalize();
		}
		aq::util::ThreadPool::Finalize();
	}


	/**
	 * T18 (a) アセット GUID の仕組み(E13a。全構成)と (b) エディタが GUID で書く・既存データの移行(E13b。PrefabAuthoring だけ Debug)、
	 * (c) コンテンツブラウザのファイル操作(E13c。全構成)
	 *
	 * 一時フォルダ(ReflectionTest_T18。終わりに消す)に試験用のマニフェストとファイルを書いて試す。
	 * 表に無い GUID の解決はコンテンツ基点を引く(Engine::Get() を使う)ので、T8 と同じく Engine を Create だけする。
	 * 最後にグローバルのマニフェストを既定のファイルから読み直して元に戻す(Reload)
	 */
	void RunAssetGuidTests(TestResults& results, const std::string& assetsPath)
	{
		namespace fs = std::filesystem;

		const bool engineCreatedHere = !aq::Engine::IsCreated();
		if (engineCreatedHere) aq::Engine::Create();

		std::error_code ec;
		fs::path        tempRoot = fs::temp_directory_path(ec) / T18_TEMP_DIR;
		fs::remove_all(tempRoot, ec);
		fs::create_directories(tempRoot, ec);
		// macOS の一時フォルダは /var が /private/var へのリンクなので、リンクを解く(T17 (c) と同じ)
		const fs::path canonicalRoot = fs::canonical(tempRoot, ec);
		if (!ec) tempRoot = canonicalRoot;

		RunAssetGuidCheckTest(results);
		RunAssetManifestTest(results, tempRoot);
		RunAssetGuidResourceTest(results, tempRoot);
		RunAssetGuidJoinPathTest(results, tempRoot);
		RunAssetDatabaseTest(results, tempRoot);

		// (b)(E13b)
		RunAssetRefRemapTest(results);
		RunAssetMigrationTest(results, tempRoot);
		RunAssetMigrationRealDataTest(results, tempRoot, assetsPath);
#ifdef AQ_DEBUG_IMGUI
		RunAssetGuidAuthoringTest(results);
#endif

		// (c)(E13c)
		RunAssetFileOpsTest(results, tempRoot);
		RunAssetReferenceScanTest(results, tempRoot);
		RunAssetFileOpsCacheTest(results, tempRoot);

		aq::res::AssetManifest::Reload();
		fs::remove_all(tempRoot, ec);
		if (engineCreatedHere) aq::Engine::Release();
	}


	/** T19 の試験データのファイル名(TEST_DATA_DIR の下) */
	static constexpr const char* T19_WAVE_GAUGE_JSON = "T19_WaveGauge.json";

	// 描画部品の排他(waveGauge と他の描画部品を 1 つの要素に持てない)は、UIObject::AddComponent が見るこのテンプレートで決まる
	static_assert(aq::ui::kIsUIRenderComponent<aq::ui::UIWaveGaugeComponent>, "UIWaveGaugeComponent は描画部品(排他の対象)");


	/** T19: Vector4 を 1 行の文字列にする(失敗の説明用) */
	std::string WaveGaugeVec4ToString(const aq::math::Vector4& v)
	{
		return "(" + std::to_string(v.x) + ", " + std::to_string(v.y) + ", " + std::to_string(v.z) + ", " + std::to_string(v.w) + ")";
	}


	/**
	 * T19: 2 つの波ゲージの部品のフィールドを比べ、違うものを「名前 期待 / 実際」で並べて返す(同じなら空)。
	 * compareTime が false なら time は比べない。値は float で正確に表せるものを使うので == で比べる
	 */
	std::string DiffWaveGaugeFields(const aq::ui::UIWaveGaugeComponent& expected, const aq::ui::UIWaveGaugeComponent& actual, const bool compareTime)
	{
		std::string diff;
		const auto addVec4 = [&diff](const char* name, const aq::math::Vector4& e, const aq::math::Vector4& a)
			{
				if (e.x != a.x || e.y != a.y || e.z != a.z || e.w != a.w) {
					diff += std::string(" ") + name + " 期待 " + WaveGaugeVec4ToString(e) + " / 実際 " + WaveGaugeVec4ToString(a);
				}
			};
		const auto addFloat = [&diff](const char* name, const float e, const float a)
			{
				if (e != a) {
					diff += std::string(" ") + name + " 期待 " + std::to_string(e) + " / 実際 " + std::to_string(a);
				}
			};

		if (expected.texturePath != actual.texturePath) {
			diff += " texturePath 期待 \"" + expected.texturePath + "\" / 実際 \"" + actual.texturePath + "\"";
		}
		addVec4("color",      expected.color,      actual.color);
		addVec4("glowColor",  expected.glowColor,  actual.glowColor);
		addVec4("trailColor", expected.trailColor, actual.trailColor);
		addFloat("fillAmount",    expected.fillAmount,    actual.fillAmount);
		addFloat("trailAmount",   expected.trailAmount,   actual.trailAmount);
		addFloat("waveAmplitude", expected.waveAmplitude, actual.waveAmplitude);
		addFloat("waveFrequency", expected.waveFrequency, actual.waveFrequency);
		addFloat("flowSpeed",     expected.flowSpeed,     actual.flowSpeed);
		addFloat("streakWidth",   expected.streakWidth,   actual.streakWidth);
		addFloat("cornerRadius",  expected.cornerRadius,  actual.cornerRadius);
		if (compareTime) {
			addFloat("time", expected.time, actual.time);
		}
		return diff;
	}


	/** T19: TestData/T19_WaveGauge.json に書いた値(ファイルと同じ値を持つ部品) */
	aq::ui::UIWaveGaugeComponent MakeT19ExpectedWaveGauge()
	{
		aq::ui::UIWaveGaugeComponent gauge;
		gauge.texturePath   = "Assets/UI/Textures/T19_WaveGauge.png";
		gauge.color         = aq::math::Vector4(0.25f, 0.5f, 0.75f, 0.875f);
		gauge.glowColor     = aq::math::Vector4(0.125f, 0.375f, 0.625f, 0.5f);
		gauge.trailColor    = aq::math::Vector4(0.0625f, 0.1875f, 0.3125f, 0.25f);
		gauge.fillAmount    = 0.625f;
		gauge.trailAmount   = 0.75f;
		gauge.waveAmplitude = 0.25f;
		gauge.waveFrequency = 1.5f;
		gauge.flowSpeed     = -2.0f;
		gauge.streakWidth   = 0.125f;
		gauge.cornerRadius  = 0.25f;
		return gauge;
	}


	/**
	 * T19 (a) ReadWaveGaugeFields: 試験データの全キーが書いた値になる。空の {} では既定のまま。streakWidth: 0 は下限(0.005)になる
	 */
	void RunWaveGaugeReadTest(TestResults& results)
	{
		using aq::ui::UIWaveGaugeComponent;

		// 試験データ(全キーを既定と違う値で書いたもの)
		{
			const std::string name = "T19 (a) ReadWaveGaugeFields 全キー";
			const std::string path = std::string(TEST_DATA_DIR) + "/" + T19_WAVE_GAUGE_JSON;
			const JsonValue   root = aq::util::JsonParser::ParseFile(path.c_str());
			if (!root["waveGauge"].IsObject()) {
				Report(results, name, false, "試験データを読めない: " + path);
			} else {
				UIWaveGaugeComponent actual;
				aq::ui::ReadWaveGaugeFields(root["waveGauge"], actual);
				const std::string diff = DiffWaveGaugeFields(MakeT19ExpectedWaveGauge(), actual, true);
				Report(results, name, diff.empty(), diff);
			}
		}

		// 空の {} では §3.1 の既定(部品の既定値)のまま
		{
			UIWaveGaugeComponent actual;
			aq::ui::ReadWaveGaugeFields(aq::util::JsonParser::ParseString("{}"), actual);
			const std::string diff = DiffWaveGaugeFields(UIWaveGaugeComponent(), actual, true);
			Report(results, "T19 (a) ReadWaveGaugeFields 空の {} は既定", diff.empty(), diff);
		}

		// 既定の値そのもの(設計書 §3.1 の表)
		{
			UIWaveGaugeComponent expected;
			expected.color         = aq::math::Vector4(0.5f, 0.05f, 0.05f, 1.0f);
			expected.glowColor     = aq::math::Vector4(1.0f, 0.5f, 0.3f, 1.0f);
			expected.trailColor    = aq::math::Vector4(1.0f, 0.9f, 0.85f, 0.45f);
			expected.fillAmount    = 1.0f;
			expected.trailAmount   = 0.0f;
			expected.time          = 0.0f;
			expected.waveAmplitude = 0.12f;
			expected.waveFrequency = 0.35f;
			expected.flowSpeed     = 0.6f;
			expected.streakWidth   = 0.06f;
			expected.cornerRadius  = 0.5f;
			const std::string diff = DiffWaveGaugeFields(expected, UIWaveGaugeComponent(), true);
			Report(results, "T19 (a) 部品の既定値が §3.1 の表と同じ", diff.empty(), diff);
		}

		// streakWidth: 0 は下限になる(PS で 0 で割らないため)
		{
			UIWaveGaugeComponent actual;
			aq::ui::ReadWaveGaugeFields(aq::util::JsonParser::ParseString("{\"streakWidth\": 0}"), actual);
			const bool passed = (actual.streakWidth == UIWaveGaugeComponent::MIN_STREAK_WIDTH) && (actual.streakWidth == 0.005f);
			Report(results, "T19 (a) ReadWaveGaugeFields streakWidth 0 は 0.005", passed,
				passed ? std::string() : "実際 " + std::to_string(actual.streakWidth));
		}
	}


	/**
	 * T19 (b) WriteWaveGaugeFields → ReadWaveGaugeFields の往復: time 以外の全フィールドが同じで、time のキーは書かれない
	 */
	void RunWaveGaugeRoundTripTest(TestResults& results)
	{
		using aq::ui::UIWaveGaugeComponent;

		UIWaveGaugeComponent source = MakeT19ExpectedWaveGauge();
		source.time = 12.5f;   // 書かれないことを確かめるため、既定と違う値にしておく

		const JsonValue written = aq::ui::WriteWaveGaugeFields(source);
		Report(results, "T19 (b) WriteWaveGaugeFields time を書かない", !written.Contains("time"),
			written.Contains("time") ? "time のキーがある" : std::string());

		// 文字列にして読み直す(ファイルへの保存と同じ経路の表記を通す)
		const JsonValue reread = aq::util::JsonParser::ParseString(aq::util::JsonSerializer::Stringify(written));
		UIWaveGaugeComponent actual;
		aq::ui::ReadWaveGaugeFields(reread, actual);
		const std::string diff = DiffWaveGaugeFields(source, actual, false);
		Report(results, "T19 (b) WriteWaveGaugeFields → ReadWaveGaugeFields の往復", diff.empty(), diff);
		Report(results, "T19 (b) 読み直した time は既定のまま", actual.time == 0.0f,
			actual.time == 0.0f ? std::string() : "実際 " + std::to_string(actual.time));
	}


	/**
	 * T19 (c) KeyBoardType::Tab は Shift の次で、既存の値(Left = 0 … Shift)は変わっていない(keys の添字なので)
	 */
	void RunKeyBoardTabTest(TestResults& results)
	{
		using aq::hid::KeyBoardType;

		struct KeyValueCase
		{
			const char*  name;
			KeyBoardType key;
			uint32_t     expected;
		};
		const KeyValueCase cases[] = {
			{ "Left",   KeyBoardType::Left,    0 }, { "Right",  KeyBoardType::Right,   1 },
			{ "Up",     KeyBoardType::Up,      2 }, { "Down",   KeyBoardType::Down,    3 },
			{ "W",      KeyBoardType::W,       4 }, { "A",      KeyBoardType::A,       5 },
			{ "S",      KeyBoardType::S,       6 }, { "D",      KeyBoardType::D,       7 },
			{ "G",      KeyBoardType::G,       8 }, { "Space",  KeyBoardType::Space,   9 },
			{ "Enter",  KeyBoardType::Enter,  10 }, { "Escape", KeyBoardType::Escape, 11 },
			{ "Num1",   KeyBoardType::Num1,   12 }, { "Num2",   KeyBoardType::Num2,   13 },
			{ "Num3",   KeyBoardType::Num3,   14 }, { "Num4",   KeyBoardType::Num4,   15 },
			{ "Shift",  KeyBoardType::Shift,  16 },
		};

		std::string detail;
		for (const KeyValueCase& c : cases) {
			const uint32_t actual = static_cast<uint32_t>(c.key);
			if (actual != c.expected) {
				detail += std::string(" ") + c.name + " 期待 " + std::to_string(c.expected) + " / 実際 " + std::to_string(actual);
			}
		}
		Report(results, "T19 (c) KeyBoardType の既存の値が変わらない", detail.empty(), detail);

		const uint32_t tab   = static_cast<uint32_t>(KeyBoardType::Tab);
		const uint32_t shift = static_cast<uint32_t>(KeyBoardType::Shift);
		Report(results, "T19 (c) KeyBoardType::Tab は Shift の次", tab == shift + 1,
			tab == shift + 1 ? std::string() : "Tab " + std::to_string(tab) + " / Shift " + std::to_string(shift));
	}


	/**
	 * T19 波ゲージ(W1。全構成)
	 *
	 * UIDocumentLoader::Load は UIContext(GPU のパイプラインを作る)が要るので使わず、
	 * UIWaveGaugeJson の純粋な関数を直接試す。画面も Engine も作らない
	 */
	void RunWaveGaugeTests(TestResults& results)
	{
		RunWaveGaugeReadTest(results);
		RunWaveGaugeRoundTripTest(results);
		RunKeyBoardTabTest(results);
	}


	int RunSelfTest(const Options& options)
	{
		// コンポーネントの登録(Application::Initialize と同じ順)
		{
			ComponentRegistry::RegisterCoreComponents();
			aq::level::RegisterLevelComponents();
		}

		TestResults results;
		RunTypeTests(results);

		if (options.assetsPath.empty()) {
			std::printf("        T3: --assets が無いので行わない\n");
		} else {
			RunAssetDump(results, options);
		}

#ifdef AQ_DEBUG_IMGUI
		RunImGuiTests(results);
#else
		std::printf("        T4 / T5: AQ_DEBUG_IMGUI が無い構成(Release)なので行わない\n");
#endif

#ifdef AQ_DEBUG_IMGUI
		RunNodeRoundTripTests(results, options);
#else
		std::printf("        T6: AQ_DEBUG_IMGUI が無い構成(Release)なので行わない(編集ノードが無い)\n");
#endif

		RunNumberFormatTests(results);
#ifdef AQ_DEBUG_IMGUI
		RunNumberFileTests(results);
#else
		std::printf("        T7 ファイル往復: AQ_DEBUG_IMGUI が無い構成(Release)なので行わない(編集ノードが無い)\n");
#endif

		RunLeadingCommentExtractTest(results);
#ifdef AQ_DEBUG_IMGUI
		RunStructureEditTests(results);
		RunValueEditTests(results);
		RunLeadingCommentSaveTest(results);
		RunUndoRedoTests(results);
#else
		std::printf("        T10 / T11 / T12 (b) / T13: AQ_DEBUG_IMGUI が無い構成(Release)なので行わない(LevelEditModel が無い)\n");
#endif

		RunSpawnTests(results);
		RunRunModeTests(results);
		RunLogTests(results);
		RunAssetTests(results);
		RunSceneViewTests(results);
#ifdef AQ_DEBUG_IMGUI
		RunReferenceOverrideTests(results);
#else
		std::printf("        T17 (a) / (b) / (c): AQ_DEBUG_IMGUI が無い構成(Release)なので行わない(LevelEditModel が無い)\n");
#endif
		RunAssetGuidTests(results, options.assetsPath);
		RunWaveGaugeTests(results);

		std::printf("[selftest] PASS %u / FAIL %u / XFAIL %u / XPASS %u\n",
			results.passCount, results.failCount, results.xfailCount, results.xpassCount);
		return (results.failCount == 0 && results.xpassCount == 0) ? 0 : 1;
	}
}


int main(int argc, char** argv)
{
	// 標準出力をバッファしない(パイプやファイルへ出しているときに落ちても、どこまで進んだかが残るように)
	setvbuf(stdout, nullptr, _IONBF, 0);

	Options options;
	if (!ParseArgs(argc, argv, options) || !options.selfTest) {
		PrintUsage();
		return 1;
	}
	return RunSelfTest(options);
}
