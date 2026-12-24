#pragma once

#include <QString>
#include <string>

// What the checks find is told by the core in English, for MCP and the command line too. The window says it in its own
// language: each kind of sentence is known here with places for the names and the measures in it.
namespace findings {
QString inLanguage(const std::string& message);
// Whether the sentence is one of those known here (a test looks after the ones that are not).
bool known(const std::string& message);
}  // namespace findings
