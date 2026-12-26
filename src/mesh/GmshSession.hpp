#pragma once

#ifdef LGFLOW_HAS_GMSH
#include <gmsh.h>

#include <mutex>

/** @brief Gmsh between start and end. It has one global state, so one mesh is made at a time. */
class GmshSession
{
public:
    GmshSession() : m_lock(mutex())
    {
        gmsh::initialize(0, nullptr, false, false);
        gmsh::option::setNumber("General.Terminal", 0);
        gmsh::option::setNumber("General.NumThreads", 1);
        gmsh::model::add("lgflow");
    }
    ~GmshSession()
    {
        try
        {
            gmsh::finalize();
        }
        catch (...)  // a destructor must not throw; the mesh is already copied
        {
        }
    }
    GmshSession(const GmshSession&)            = delete;
    GmshSession& operator=(const GmshSession&) = delete;

private:
    static std::mutex& mutex()
    {
        static std::mutex instance;
        return instance;
    }
    std::lock_guard<std::mutex> m_lock;
};
#endif
