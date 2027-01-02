#include <catch2/catch_test_macros.hpp>

#include "project/FissionDialogueProject.h"

#include <algorithm>
#include <string>

using namespace geck::project;

namespace {

FissionDialogueProject makeDialogue()
{
    FissionDialogueProject result;
    result.scriptName = "guardtalk";
    result.startNode = "start";

    FissionDialogueNode start;
    start.id = "start";
    start.replyMessageId = 100;
    start.replyText = "What do you want?";
    start.replyAudio = "guard_hello";
    start.options.push_back({ 101, "Ask about the town.", "town", false, 4, FissionDialogueReaction::Good });
    start.options.push_back({ 102, "Uh...", "end", false, -3, FissionDialogueReaction::Neutral });

    FissionDialogueNode town;
    town.id = "town";
    town.replyMessageId = 110;
    town.replyText = "This is our town.";
    town.options.push_back({ 111, "Thanks.", "end", false, 0, FissionDialogueReaction::Bad });

    result.nodes = { start, town };
    return result;
}

const FissionDialogueProjectFile* findFile(const FissionDialogueProjectFiles& files, const std::string& path)
{
    const auto found = std::find_if(files.files.begin(), files.files.end(), [&path](const auto& file) {
        return file.relativePath == path;
    });
    return found == files.files.end() ? nullptr : &*found;
}

} // namespace

TEST_CASE("FISSION dialogue project generates native script messages and an isolated SSL include",
    "[project][fission][dialogue][serialization]")
{
    const FissionDialogueProject dialogue = makeDialogue();
    CHECK(validateFissionDialogueProject(dialogue).empty());

    std::string error;
    const auto files = serializeFissionDialogueProject(dialogue, 128, &error);
    REQUIRE(files.has_value());
    CHECK(error.empty());
    REQUIRE(files->files.size() == 2);

    const auto* messages = findFile(*files, "text/english/dialog/guardtalk.msg");
    REQUIRE(messages != nullptr);
    CHECK(findFile(*files, "dialog/guardtalk.msg") == nullptr);
    CHECK(messages->contents ==
        "{100}{guard_hello}{What do you want?}\n"
        "{101}{}{Ask about the town.}\n"
        "{102}{}{Uh...}\n"
        "{110}{}{This is our town.}\n"
        "{111}{}{Thanks.}\n");

    const auto* source = findFile(*files, "scripts/guardtalk_dialogue.ssl");
    REQUIRE(source != nullptr);
    CHECK(source->contents.find("start_gdialog(129, self_obj, 4, -1, -1);") != std::string::npos);
    CHECK(source->contents.find("gsay_reply(129, 100);") != std::string::npos);
    CHECK(source->contents.find("giq_option(4, 129, 101, muck_dialogue_guardtalk_town, 49);") != std::string::npos);
    CHECK(source->contents.find("giq_option(-3, 129, 102, muck_dialogue_guardtalk_end, 50);") != std::string::npos);
    CHECK(source->contents.find("gsay_option(129, 111, muck_dialogue_guardtalk_end, 51);") != std::string::npos);
    CHECK(fissionDialogueTalkProcedureName("guardtalk") == "muck_dialogue_guardtalk_talk");
    CHECK(fissionDialogueIncludeDirective("guardtalk") == "#include \"guardtalk_dialogue.ssl\"");
}

TEST_CASE("FISSION dialogue validation rejects invalid node links, duplicate messages and unsafe text",
    "[project][fission][dialogue][validation]")
{
    auto dialogue = makeDialogue();
    CHECK(validateFissionDialogueProject(dialogue).empty());

    dialogue.nodes[0].options[0].target = "missing";
    CHECK_FALSE(validateFissionDialogueProject(dialogue).empty());

    dialogue = makeDialogue();
    dialogue.nodes[0].options[0].target = "TOWN";
    dialogue.startNode = "START";
    CHECK(validateFissionDialogueProject(dialogue).empty());
    std::string generatedError;
    const auto caseInsensitiveFiles = serializeFissionDialogueProject(dialogue, 128, &generatedError);
    REQUIRE(caseInsensitiveFiles.has_value());
    const auto* caseInsensitiveSource = findFile(*caseInsensitiveFiles, "scripts/guardtalk_dialogue.ssl");
    REQUIRE(caseInsensitiveSource != nullptr);
    CHECK(caseInsensitiveSource->contents.find("call muck_dialogue_guardtalk_start;") != std::string::npos);
    CHECK(caseInsensitiveSource->contents.find("giq_option(4, 129, 101, muck_dialogue_guardtalk_town, 49);") != std::string::npos);

    dialogue = makeDialogue();
    dialogue.nodes[0].options[0].messageId = dialogue.nodes[1].replyMessageId;
    CHECK_FALSE(validateFissionDialogueProject(dialogue).empty());

    dialogue = makeDialogue();
    dialogue.nodes[1].replyText = "Invalid } message";
    CHECK_FALSE(validateFissionDialogueProject(dialogue).empty());

    dialogue = makeDialogue();
    dialogue.nodes[0].options[0].intelligence = 99;
    CHECK_FALSE(validateFissionDialogueProject(dialogue).empty());

    dialogue = makeDialogue();
    dialogue.nodes[0].options[0].reaction = static_cast<FissionDialogueReaction>(99);
    CHECK_FALSE(validateFissionDialogueProject(dialogue).empty());

    dialogue = makeDialogue();
    for (int index = 0; index < static_cast<int>(kFissionDialogueMaximumOptionsPerNode - 2); ++index) {
        dialogue.nodes[0].options.push_back({ 200 + index, "More.", "end", false, 0, FissionDialogueReaction::Neutral });
    }
    CHECK(validateFissionDialogueProject(dialogue).empty());
    dialogue.nodes[0].options.push_back({ 999, "Too many.", "end", false, 0, FissionDialogueReaction::Neutral });
    CHECK_FALSE(validateFissionDialogueProject(dialogue).empty());

    dialogue = makeDialogue();
    dialogue.nodes[1].id = "start";
    CHECK_FALSE(validateFissionDialogueProject(dialogue).empty());
}

TEST_CASE("FISSION dialogue serializer rejects an invalid runtime script index",
    "[project][fission][dialogue][validation]")
{
    std::string error;
    CHECK_FALSE(serializeFissionDialogueProject(makeDialogue(), -1, &error).has_value());
    CHECK_FALSE(error.empty());
    CHECK_FALSE(serializeFissionDialogueProject(makeDialogue(), 4096, &error).has_value());
}
