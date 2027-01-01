#include "cli/GvarRefs.h"

#include "fission/FissionGvarReferences.h"
#include "reader/TextParsing.h"
#include "resource/GameResources.h"

#include <nlohmann/json.hpp>

#include <string>
#include <utility>

namespace geck::cli {
namespace {

using ordered_json = nlohmann::ordered_json;

std::string baseName(const std::string& path)
{
    const auto slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

} // namespace

int findGvarRefs(resource::GameResources& resources, const std::string& gvarName, std::ostream& out)
{
    if (gvarName.empty()) {
        out << "{\"gvar\":\"\",\"refs\":[],\"stats\":{\"refs\":0,\"setters\":0,\"scripts\":0}}\n";
        return 1; // An empty name would match every line.
    }

    const fission::FissionGvarReferenceReport report =
        fission::findFissionGvarReferences(resources.files(), gvarName);
    if (report.references.empty() && report.scanError.empty()) {
        out << "{\"gvar\":" << ordered_json(gvarName).dump()
            << ",\"refs\":[],\"stats\":{\"refs\":0,\"setters\":0,\"scripts\":0}}\n";
        // Scanned sources but found nothing is a valid unused answer. No
        // mounted source files means the result is incomplete, not unused.
        return report.sourcesScanned ? 0 : 1;
    }
    if (report.references.empty()) {
        ordered_json root = {
            { "gvar", gvarName },
            { "refs", ordered_json::array() },
            { "stats", { { "refs", 0 }, { "setters", 0 }, { "scripts", 0 } } },
            { "scanError", report.scanError },
        };
        out << root.dump(2, ' ', false, ordered_json::error_handler_t::replace) << "\n";
        return 1;
    }

    auto references = ordered_json::array();
    for (const fission::FissionGvarSourceReference& reference : report.references) {
        references.push_back({
            { "script", baseName(reference.sourcePath) },
            { "line", reference.line },
            { "kind", reference.kind == fission::FissionGvarReferenceKind::Write ? "set" : "get" },
            { "text", geck::text::trim(reference.text) },
        });
    }

    ordered_json root;
    root["gvar"] = gvarName;
    root["refs"] = std::move(references);
    root["stats"] = {
        { "refs", root["refs"].size() },
        { "setters", report.setterCount },
        { "scripts", report.sourceCount },
        { "capped", report.truncated },
    };
    if (!report.scanError.empty()) {
        root["scanError"] = report.scanError;
    }
    out << root.dump(2, ' ', false, ordered_json::error_handler_t::replace) << "\n";
    return report.scanError.empty() ? 0 : 1;
}

} // namespace geck::cli
