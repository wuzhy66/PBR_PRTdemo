#ifndef PRT_GL_DEBUG_LABELS_H
#define PRT_GL_DEBUG_LABELS_H

#include <glad/glad.h>

#include <cstddef>
#include <cstring>

namespace PrtGlDebug
{

inline bool hasCoreDebug()
{
    return GLAD_GL_VERSION_4_3 && glad_glPushDebugGroup != NULL
        && glad_glPopDebugGroup != NULL && glad_glObjectLabel != NULL;
}

inline bool hasKhrDebug()
{
    return GLAD_GL_KHR_debug && glad_glPushDebugGroupKHR != NULL
        && glad_glPopDebugGroupKHR != NULL && glad_glObjectLabelKHR != NULL;
}

inline bool isAvailable()
{
    return hasCoreDebug() || hasKhrDebug();
}

inline void pushGroup(const char* name)
{
    if (hasCoreDebug())
        glad_glPushDebugGroup(GL_DEBUG_SOURCE_APPLICATION, 0, -1, name);
    else if (hasKhrDebug())
        glad_glPushDebugGroupKHR(GL_DEBUG_SOURCE_APPLICATION, 0, -1, name);
}

inline void popGroup()
{
    if (hasCoreDebug())
        glad_glPopDebugGroup();
    else if (hasKhrDebug())
        glad_glPopDebugGroupKHR();
}

inline void labelObject(GLenum identifier, GLuint object, const char* name)
{
    if (object == 0 || name == NULL)
        return;

    const GLsizei length = static_cast<GLsizei>(std::strlen(name));
    if (hasCoreDebug())
        glad_glObjectLabel(identifier, object, length, name);
    else if (hasKhrDebug())
        glad_glObjectLabelKHR(identifier, object, length, name);
}

class ScopedGroup
{
public:
    explicit ScopedGroup(const char* name) : active_(isAvailable())
    {
        if (active_)
            pushGroup(name);
    }

    ~ScopedGroup()
    {
        if (active_)
            popGroup();
    }

private:
    ScopedGroup(const ScopedGroup&);
    ScopedGroup& operator=(const ScopedGroup&);

    bool active_;
};

} // namespace PrtGlDebug

#endif
