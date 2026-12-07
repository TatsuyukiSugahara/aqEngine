#pragma once


namespace aq
{
	namespace debug
	{
		/** デバッグ出力 (Win32/UWP = OutputDebugStringA, Mac = stderr) */
		void OutputString(const char* str);


		/**
		 * ログ 1 回分の文字列を受け取る関数。どのスレッドからも呼ばれる。
		 * 中でログを出してはいけない(StartupMark のロックの中で呼ぶため)
		 */
		using LogListener = void (*)(const char* text);

		/** 受け取る関数を 1 つ登録する(nullptr で外す)。登録は全プラットフォームで同じ(実装は aq.cpp) */
		void SetLogListener(LogListener listener);

		/** 受け取る関数が登録されていれば渡す(EnginePrintf と StartupMark が呼ぶ) */
		void NotifyLogListener(const char* text);
	}


	/**
	 * アプリ名。ユーザーデータの保存先フォルダ名(Win32 の %LOCALAPPDATA%\<名前>\、Mac の Application Support/<名前>/)と
	 * Android の logcat のタグに使う。既定は "AquaDash"(従来の固定値と同じ)。
	 *
	 * ゲームは `app::RegisterAppModules` の中で設定する(Editor もゲームの main も、そこを必ず通る)。
	 * 保存先は最初の GetUserDataDirectory() 呼び出しで決まるので、それより前に 1 度だけ呼ぶ。
	 * 起動時のシングルスレッドの区間でだけ呼ぶこと(排他しない)。
	 * 実装は aq.cpp(全プラットフォーム共通)。
	 */
	void SetAppName(const char* name);

	/** 現在のアプリ名。常に有効な文字列(空にはならない) */
	const char* GetAppName();
}
