#include <string>

#include "inject.h"
#include "log.h"
#include "zygisk.h"

using zygisk::Api;
using zygisk::AppSpecializeArgs;
using zygisk::ServerSpecializeArgs;

class MyModule : public zygisk::ModuleBase {
 public:
    void onLoad(Api *api, JNIEnv *env) override {
        this->api = api;
        this->env = env;
    }

    void preAppSpecialize(AppSpecializeArgs *args) override {
        const char *raw_app_name = env->GetStringUTFChars(args->nice_name, nullptr);
        const char *raw_data_dir = env->GetStringUTFChars(args->app_data_dir, nullptr);
        std::string app_name = raw_app_name == nullptr ? "" : raw_app_name;
        std::string data_dir = raw_data_dir == nullptr ? "" : raw_data_dir;
        if (raw_app_name != nullptr) {
            env->ReleaseStringUTFChars(args->nice_name, raw_app_name);
        }
        if (raw_data_dir != nullptr) {
            env->ReleaseStringUTFChars(args->app_data_dir, raw_data_dir);
        }
        if (!app_name.empty() && !data_dir.empty()) {
            prepare_injection(app_name, data_dir, args->uid, args->gid);
        }
    }

    void postAppSpecialize(const AppSpecializeArgs *args) override {
        (void)args;
        if (!start_injection()) {
            this->api->setOption(zygisk::Option::DLCLOSE_MODULE_LIBRARY);
        }
    }

 private:
    Api *api;
    JNIEnv *env;
};

REGISTER_ZYGISK_MODULE(MyModule)
