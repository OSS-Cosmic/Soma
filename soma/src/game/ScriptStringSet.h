#ifndef SOMA_SCRIPT_STRING_SET_H
#define SOMA_SCRIPT_STRING_SET_H

#include <set>
#include <string>

namespace hpl3script {

// HPL3 cScriptStringSet. Keeps every copy that is added: HintHandler counts how
// often a hint was given.
struct cScriptStringSet {
  std::multiset<std::string> values;
};

} // namespace hpl3script

#endif // SOMA_SCRIPT_STRING_SET_H
