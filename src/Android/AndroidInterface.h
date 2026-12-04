#pragma once

#include <QtCore/QJniEnvironment>
#include <QtCore/QLoggingCategory>
#include <QtCore/QString>

#include <functional>

namespace AndroidInterface {
void setNativeMethods();
bool checkStoragePermissions();
QString getSDCardPath();
void setKeepScreenOn(bool on);
void openFileImportDialog(const QString& destPath, std::function<void(const QString&)> callback);
/// Advertises a DNS-SD service on the local network, named "<serviceName>-<uuid()>". Replaces the service
/// which was advertised before, if any.
void broadcast(const QString& serviceName, const QString& serviceType, int port);
/// Short id which is unique to this run of the application. Lets us recognize our own service advertisement.
QString uuid();

constexpr const char* kJniQGCActivityClassName = "org/mavlink/qgroundcontrol/QGCActivity";
constexpr const char* kJniMDNSManagerClassName = "org/mavlink/qgroundcontrol/MDNSManager";

template <typename T>
class JniLocalRef
{
public:
    JniLocalRef(JNIEnv* env, T ref = nullptr) : _env(env), _ref(ref)
    {
    }

    ~JniLocalRef()
    {
        reset();
    }

    JniLocalRef(const JniLocalRef&) = delete;
    JniLocalRef& operator=(const JniLocalRef&) = delete;

    JniLocalRef(JniLocalRef&& other) noexcept : _env(other._env), _ref(other._ref)
    {
        other._ref = nullptr;
    }

    JniLocalRef& operator=(JniLocalRef&& other) noexcept
    {
        if (this == &other) {
            return *this;
        }

        reset();
        _env = other._env;
        _ref = other._ref;
        other._ref = nullptr;
        return *this;
    }

    T get() const
    {
        return _ref;
    }

    operator T() const
    {
        return _ref;
    }

    void reset(T ref = nullptr)
    {
        if (_env && _ref) {
            _env->DeleteLocalRef(_ref);
        }
        _ref = ref;
    }

private:
    JNIEnv* _env = nullptr;
    T _ref = nullptr;
};

template <typename... Args>
inline bool callStaticIntMethod(QJniEnvironment& env, jclass cls, jmethodID method, const char* caller,
                                const QLoggingCategory& logCategory, jint& result, Args... args)
{
    result = env->CallStaticIntMethod(cls, method, args...);
    if (env.checkAndClearExceptions()) {
        qCWarning(logCategory) << "Exception occurred while calling" << caller;
        return false;
    }

    return true;
}

template <typename... Args>
inline bool callStaticBooleanMethod(QJniEnvironment& env, jclass cls, jmethodID method, const char* caller,
                                    const QLoggingCategory& logCategory, jboolean& result, Args... args)
{
    result = env->CallStaticBooleanMethod(cls, method, args...);
    if (env.checkAndClearExceptions()) {
        qCWarning(logCategory) << "Exception occurred while calling" << caller;
        return false;
    }

    return true;
}
}  // namespace AndroidInterface
