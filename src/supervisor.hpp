#pragma once
#include "library.hpp"

namespace rddragon::supervisor {
Stamp catalogStamp();
bool readCatalog(const Stamp &file, Catalog &out);
bool available();
bool send(const string &session, const char *op, const Choice &choice);
} // namespace rddragon::supervisor
