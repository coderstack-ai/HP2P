#include "utils.h"

std::string GetProgramName(const std::string &exe_path) {
  size_t last_slash = exe_path.find_last_of("/\\");
  std::string process_name = (last_slash != std::string::npos)
                                 ? exe_path.substr(last_slash + 1)
                                 : exe_path;
  return process_name;
}
