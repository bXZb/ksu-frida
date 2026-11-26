#ifndef KSUFRIDA_INJECT_H
#define KSUFRIDA_INJECT_H

#include <string>

void inject_lib(std::string const& lib_path, std::string const& logContext, bool remap_now = true);

// Called from preAppSpecialize, while the process can still read the module directory.
void prepare_injection(std::string const& app_name, std::string const& app_data_dir, int uid, int gid);

// Called from postAppSpecialize. Returns false when this process is not a target.
bool start_injection();

#endif  // KSUFRIDA_INJECT_H
