// SPDX-License-Identifier: GPL-2.0-or-later
#include "filename-templates.hpp"
#include <QCoreApplication>
#include <cstdio>
#include <cstdlib>
namespace {
void check(bool value, const char *message)
{
	if (!value) {
		std::fprintf(stderr, "FAIL: %s\n", message);
		std::exit(1);
	}
}
} // namespace
int main(int argc, char **argv)
{
	QCoreApplication app(argc, argv);
	Filenames::Settings state;
	check(state.ignoredApplications.isEmpty() && !state.ignoredApplicationsConfigured,
	      "fresh settings wait for the user's application choices instead of shipping a block list");
	check(!Filenames::Settings::decode("{\"version\":2}").ignoredApplicationsConfigured &&
		      !Filenames::Settings::decode(state.encode()).ignoredApplicationsConfigured,
	      "missing and not-yet-configured lists retain first-open selection across saves");
	check(Filenames::Settings::decode("{\"version\":2,\"ignoredApplications\":[]}").ignoredApplicationsConfigured,
	      "legacy intentionally empty lists are preserved as configured");
	const auto legacy = Filenames::Settings::decode("{\"version\":2,\"ignoredApplications\":[\"Browser.exe\"]}");
	check(legacy.ignoredApplicationsConfigured && legacy.ignoredApplications == QStringList{"Browser.exe"},
	      "legacy saved application choices bypass setup without adding or removing entries");
	{
		auto exclusions = state;
		exclusions.ignoredApplications = {"Browser.exe", "Editor.exe"};
		exclusions.ignoredApplicationsConfigured = true;
		check(Filenames::Settings::decode(exclusions.encode()).ignoredApplications ==
			      exclusions.ignoredApplications,
		      "custom application exclusions survive settings serialization");
		exclusions.ignoredApplications.clear();
		check(Filenames::Settings::decode(exclusions.encode()).ignoredApplications.isEmpty(),
		      "an intentionally empty ignore list is not replaced by defaults");
	}
	state.ids = {{"General", "g"}, {"ARC Raiders", "a"}};
	state.globalPreset = "g";
	state.templates.insert("t", {"Game + timestamp", "{game} - %CCYY-%MM-%DD %hh-%mm-%ss"});
	state.presets.insert("g", {{"template:t", {}}, {"obs", {}}});
	state.presets.insert("a", {{"global", {}}, {"custom", "{label} - Highlight - {counter}"}});
	check(Filenames::validate(state).isEmpty(), "valid shared-template and global preset graph");
	check(Filenames::Settings::decode(state.encode()).encode() == state.encode(),
	      "stable identity and rules survive serialization");
	const auto pattern = Filenames::patternFor(state, "a", false);
	check(pattern == state.templates["t"].pattern, "global preset supplies pattern");
	check(Filenames::compile(pattern, {"ARC Raiders", {}, "arc.exe"}, "OBS", 2).startsWith("ARC Raiders - "),
	      "inherited pattern expands requesting preset context");
	check(Filenames::patternFor(state, "g", true).isEmpty(), "OBS output rule bypasses templates");
	check(Filenames::compile("{game} {obs_filename}", {"No exe", {}, {}}, "%Y", 1) == "No exe %Y",
	      "manual preset requires no executable and preserves native tokens");
	check(Filenames::compile("{game}", {"100%CCYY/{counter}", {}, {}}, "OBS", 2) == "100_CCYY_{counter}",
	      "metadata cannot inject OBS or plugin tokens or paths");
	check(Filenames::compile("{{literal}}-{counter}", {}, "OBS", 7) == "{literal}-7",
	      "literal braces and output counter expand once");
	int native = 0;
	for (const auto &token : Filenames::tokens()) {
		check(Filenames::validatePattern(token.code).isEmpty(), "every discoverable token is accepted");
		if (token.code.startsWith('%'))
			++native;
	}
	check(native == 28, "all 28 native OBS filename tokens are catalogued");
	for (const auto &bad : {"{unknown}", "%Q", "../escape", "/absolute", "C:\\path", "a//b", "bad:name", "a/../b",
				".. /escape", ".../escape", ""})
		check(!Filenames::validatePattern(bad).isEmpty(), "invalid templates and escaping paths are rejected");
	check(Filenames::validatePattern("%CCYY/%MM/{game} - %hh-%mm-%ss").isEmpty(),
	      "native date subfolders remain supported");
	const auto local = Filenames::presetOnly(state);
	check(local.globalPreset.isEmpty() && local.templates.isEmpty(),
	      "migration removes global and library ownership");
	check(local.presets["a"].recording.source == "custom" && local.presets["a"].recording.pattern == pattern &&
		      local.presets["g"].recording.pattern == pattern,
	      "migration copies assigned and inherited patterns into each preset");
	check(Filenames::validate(local).isEmpty() && Filenames::presetOnly(local).encode() == local.encode(),
	      "per-preset migration is valid and idempotent");
	auto gameRule = local;
	gameRule.presets["a"].replay = {"game", {}};
	check(Filenames::validate(gameRule).isEmpty() &&
		      Filenames::patternFor(gameRule, "a", true) == "{game}_{obs_filename}",
	      "linked-game rule supports replay independently");

	auto automatic = Filenames::Settings{};
	automatic.presets.insert("a", {{"auto", {}}, {"auto", {}}});
	check(Filenames::validate(automatic).isEmpty(), "Auto accepted for both outputs");
	for (bool replay : {false, true}) {
		Filenames::Context context{"Unrelated nickname", {}, {}};
		auto pattern = Filenames::patternForContext(automatic, "a", replay, context, "Game.exe");
		check(Filenames::compile(pattern, context, "OBS", 1) == "Game_OBS",
		      "Auto uses detected executable rather than preset nickname");
		context = {"Nickname", "Friendly game", "Linked.exe"};
		pattern = Filenames::patternForContext(automatic, "a", replay, context, "Other.exe");
		check(Filenames::compile(pattern, context, "OBS", 1) == "Friendly game_OBS",
		      "Auto prefers filename label");
		context = {"Nickname", {}, "Linked.exe"};
		pattern = Filenames::patternForContext(automatic, "a", replay, context, "Other.exe");
		check(Filenames::compile(pattern, context, "OBS", 1) == "Linked_OBS",
		      "Auto prefers explicit link over detection");
		context = {"Nickname", {}, {}};
		check(Filenames::patternForContext(automatic, "a", replay, context).isEmpty(),
		      "Auto without a detected game preserves OBS naming");
	}
	check(Filenames::Preset{}.recording.source == "obs" && Filenames::Preset{}.replay.source == "obs",
	      "both outputs default to original OBS filenames");

	const auto oldFolderMode = Filenames::Settings::decode(R"({"version":2,"unmatched":{"folderSource":"obs"}})");
	check(oldFolderMode.unmatchedKeepCurrent,
	      "legacy OBS folder label migrates to its actual keep-current behavior");
	auto obsMode = Filenames::Settings{};
	auto gameFolders = Filenames::Settings{};
	gameFolders.unmatchedConfigured = true;
	gameFolders.unmatchedGameFolders = true;
	gameFolders.unmatchedGameParent = QCoreApplication::applicationDirPath();
	const auto gameRestored = Filenames::Settings::decode(gameFolders.encode());
	check(gameRestored.unmatchedGameFolders && !gameRestored.unmatchedKeepCurrent &&
		      gameRestored.unmatchedGameParent == gameFolders.unmatchedGameParent &&
		      Filenames::validate(gameRestored).isEmpty(),
	      "game-folder mode and its parent survive serialization");
	gameFolders.unmatchedGameParent = "relative";
	check(!Filenames::validate(gameFolders).isEmpty(), "automatic game folders require an absolute parent");
	obsMode.unmatchedConfigured = true;
	obsMode.unmatchedKeepCurrent = false;
	check(!Filenames::Settings::decode(obsMode.encode()).unmatchedKeepCurrent,
	      "new OBS folder mode persists distinctly from keep-current");
	auto unmatched = Filenames::Settings{};
	unmatched.unmatchedConfigured = true;
	unmatched.unmatchedCustomFolder = true;
	unmatched.unmatchedFolder = QCoreApplication::applicationDirPath();
	unmatched.unmatched = {{"obs", {}}, {"custom", "Clips_%CCYY_{counter}"}};
	const auto restored = Filenames::Settings::decode(unmatched.encode());
	check(restored.unmatchedConfigured && restored.unmatched.recording.source == "obs" &&
		      restored.unmatched.replay.pattern == "Clips_%CCYY_{counter}",
	      "independent unmatched output rules survive serialization");
	check(restored.unmatchedCustomFolder && restored.unmatchedFolder == unmatched.unmatchedFolder,
	      "unmatched folder choice and custom path survive serialization");
	check(Filenames::presetOnly(restored).encode() == restored.encode(), "migration preserves unmatched rules");
	check(Filenames::validate(restored).isEmpty(), "valid unmatched custom naming is accepted");
	unmatched.unmatched.replay.pattern = "../escape";
	check(!Filenames::validate(unmatched).isEmpty(), "unmatched patterns receive the same path-safety validation");
	state.presets["g"].recording = {"global", {}};
	check(!Filenames::validate(state).isEmpty() && Filenames::patternFor(state, "a", false).isEmpty(),
	      "global self-inheritance fails closed");
	state.presets["g"].recording = {"template:t", {}};
	state.templates.remove("t");
	check(!Filenames::validate(state).isEmpty(), "deleting referenced template is blocked");
	state.globalPreset = "deleted";
	check(!Filenames::validate(state).isEmpty(), "deleting global preset requires replacing reference");
	std::puts("Filename template contracts passed");
	return 0;
}
