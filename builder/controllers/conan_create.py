from .wrappers import Conan

import logging


class ConanCreateController(object):
    def __init__(self):
        self.conan = Conan()

    def create(self, host_profile, build_profile, cache_dir, spec_cache_dir, bundle_path):
        logging.debug(
            f"Creating Conan package for profile host:'{host_profile}', build:'{build_profile}', cache_dir:'{cache_dir}'..."
        )
        self.conan.check_availability()
        self.conan.create(host_profile, build_profile, cache_dir, spec_cache_dir, bundle_path)
