#include "cli.hpp"
#include "platform.hpp"

int main(int argc, char** argv) {
  kalideck::plat::init_platform();
  int rc = kalideck::cli::run(argc, argv);
  kalideck::plat::shutdown_platform();
  return rc;
}
