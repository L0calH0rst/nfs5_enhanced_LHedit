#pragma once

// Which track objects are really visible from where, computed once per loaded track.
// The occlusion walls of the track file are lines in the top view without height, so they also drop
// objects that are in plain sight. This table lets 'Detail::OcclusionHook' keep those objects. It never drops one.
//
// Places: the way points of the track ['SimD'] at two heights and the replay cameras. From each place all objects are
// drawn into a small cube of object numbers and depths on low priority background threads. The game
// thread only copies the track once and reads finished places.
//
// The part without game access [ReadSightGeometry, SightRenderer, SightTrack] is also built into the offline test.

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace nfs5
{
    struct SightObject
    {
        // Centre and radius of the finest model in the world.
        float m_Sphere[4] = {};

        // Beyond this distance the game may not draw the object, then it hides nothing.
        float m_Range = 0.0f;

        // Triangles in 'SightGeometry::m_Corners', solid ones first, the others also have an entry in 'm_Holes'.
        std::uint32_t m_First = 0;
        std::uint32_t m_Solid = 0;
        std::uint32_t m_Count = 0;
        std::uint32_t m_FirstHole = 0;
    };

    // Texture of a triangle with holes [leaves, fences].
    struct SightHole
    {
        static constexpr std::int32_t NO_MASK = -1;

        // Index in 'SightGeometry::m_Masks', without one [water] it is seen everywhere and hides nothing.
        std::int32_t m_Mask = NO_MASK;
        float m_Uv[3][2] = {};
    };

    // Where a texture is solid, from its alpha channel.
    struct SightMask
    {
        static constexpr int SIZE = 64;

        enum Cell : std::uint8_t
        {
            CELL_EMPTY = 0,
            CELL_PARTLY = 1,
            CELL_SOLID = 2
        };

        std::array<std::uint8_t, SIZE * SIZE> m_Cells = {};
    };

    // Material of the track, index is its number.
    struct SightMaterial
    {
        enum Kind : std::uint8_t
        {
            KIND_SOLID,
            KIND_HOLES,
            KIND_CLEAR
        };

        Kind m_Kind = KIND_SOLID;
        std::array<char, 4> m_Image = {};
        std::int32_t m_Mask = SightHole::NO_MASK;
    };

    struct SightPlace
    {
        float m_Position[3] = {};
        bool m_Camera = false;
    };

    struct SightGeometry
    {
        // Index is the number of the 'Arti' entry in the track container.
        std::vector<SightObject> m_Objects;

        // Nine floats per triangle.
        std::vector<float> m_Corners;
        std::vector<SightHole> m_Holes;
        std::vector<SightMask> m_Masks;

        // Offset of the first 'Arti' entry in the container.
        std::uint32_t m_FirstEntry = 0;
    };

    // Reads a private copy of the 'Trak' container, every access is checked against 'size'. 'image_path' is the '.fsh'
    // with the textures, without it leaves and fences count as closed.
    [[nodiscard]] bool ReadSightGeometry(
        const std::uint8_t * data,
        std::size_t size,
        const std::string & image_path,
        SightGeometry & geometry,
        std::vector<SightPlace> & places
    );

    // Adds the positions of '<track>_cameras.scn'.
    void ReadSightCameras(
        const std::string & path,
        std::vector<SightPlace> & places
    );

    // Draws the track from one place in four directions and reports the objects that own a pixel.
    class SightRenderer
    {
    public:

        // Pixels per 90 degrees and rows, about 35 degrees up and down.
        static constexpr int WIDTH = 384;
        static constexpr int HEIGHT = 272;

    private:

        static constexpr std::uint16_t NOTHING = 0xFFFF;

        std::vector<float> m_Depth;
        std::vector<std::uint16_t> m_Owner;
        std::vector<std::uint32_t> m_Order;
        std::vector<float> m_Gap;

        // 'solid': the solid triangles or those with holes. 'hides': fills depth and owner, else only tests against the
        // depth and marks the object in 'seen'.
        void DrawObject(
            const SightGeometry & geometry,
            std::uint32_t number,
            const float * eye,
            bool solid,
            bool hides,
            std::vector<std::uint8_t> & seen
        );

    public:

        // 'seen' gets one byte per object.
        void Draw(
            const SightGeometry & geometry,
            const float * eye,
            std::vector<std::uint8_t> & seen
        );
    };

    // Table of one track with the threads that fill it.
    class SightTrack : public std::enable_shared_from_this<SightTrack>
    {
    private:

        // Shared by all loads of the same track, a restarted race goes on with it.
        struct Results
        {
            std::uint64_t m_Hash = 0;
            std::uint32_t m_FirstEntry = 0;
            std::uint32_t m_Objects = 0;
            std::uint32_t m_Words = 0;
            std::vector<SightPlace> m_Places;
            std::vector<std::uint32_t> m_Bits;
            std::unique_ptr<std::atomic<std::uint8_t>[]> m_State;
            std::atomic<std::uint32_t> m_Done = 0;
            std::atomic<std::int64_t> m_BusyMicroseconds = 0;
        };

        std::vector<std::uint8_t> m_Copy;
        std::string m_Path;
        SightGeometry m_Geometry;
        std::shared_ptr<Results> m_Results;
        std::shared_ptr<Results> m_Previous;
        std::mutex m_PickLock;
        std::array<std::atomic<float>, 3> m_Focus = {};
        std::atomic<bool> m_Ready = false;
        std::atomic<bool> m_Cancel = false;
        std::atomic<int> m_Threads = 0;
        std::int64_t m_StartTime = 0;

        struct ThreadStart;

        static unsigned long __stdcall ThreadProc(
            void * parameter
        );

        bool StartThread(
            bool first
        );

        bool Prepare();

        int PickPlace();

        void Work();

    public:

        // 'path' is the track without extension. 'previous' may be null, its finished places are used again when it is the same track.
        [[nodiscard]] static std::shared_ptr<SightTrack> Create(
            std::vector<std::uint8_t> copy,
            std::string path,
            const SightTrack * previous,
            const float * focus
        );

        // Starts the background threads.
        void Start();

        // The threads leave after the place they work on.
        void Cancel()
        {
            m_Cancel.store( true, std::memory_order_relaxed );
        }

        // Places near this position are computed first.
        void SetFocus(
            const float * position
        );

        [[nodiscard]] bool IsReady() const
        {
            return m_Ready.load( std::memory_order_acquire );
        }

        // Offline test: reads and computes everything on the calling thread and 'threads' more.
        bool ComputeAll(
            int threads
        );

        // Number of finished places, changes whenever 'Collect' may return more.
        [[nodiscard]] std::uint32_t GetDone() const
        {
            return IsReady() ? m_Results->m_Done.load( std::memory_order_acquire ) : 0;
        }

        // Union of the finished places around 'position', false if none is near.
        bool Collect(
            const float * position,
            std::vector<std::uint32_t> & bits
        ) const;

        [[nodiscard]] std::uint32_t GetFirstEntry() const
        {
            return m_Results->m_FirstEntry;
        }

        [[nodiscard]] std::uint32_t GetObjectCount() const
        {
            return m_Results->m_Objects;
        }

        [[nodiscard]] const std::vector<SightPlace> & GetPlaces() const
        {
            return m_Results->m_Places;
        }

        [[nodiscard]] double GetBusySeconds() const
        {
            return static_cast<double>(m_Results->m_BusyMicroseconds.load()) * 1.0e-6;
        }
    };

    // Game side, only used on the thread that draws the track.
    class TrackSight
    {
    private:

        struct View
        {
            float m_Position[3] = {};
            std::uint32_t m_Done = 0;
            bool m_Valid = false;
            bool m_Near = false;
            std::vector<std::uint32_t> m_Bits;
        };

        static constexpr std::size_t VIEW_COUNT = 4;

        std::shared_ptr<SightTrack> m_Track;
        const std::uint8_t * m_Container = nullptr;
        std::uint32_t m_Size = 0;
        std::string m_Path;

        std::array<View, VIEW_COUNT> m_Views;
        std::size_t m_NextView = 0;
        const View * m_Current = nullptr;
        std::uint32_t m_ViewNumber = 0;
        bool m_HasViewNumber = false;

        std::uint64_t m_KeptObjects = 0;
        std::uint32_t m_KeptNow = 0;
        std::uint32_t m_KeptMost = 0;
        std::uint32_t m_ViewsSinceLog = 0;
        std::uint64_t m_LogTime = 0;

        TrackSight() = default;

        void Follow(
            const float * camera
        );

        void BeginView(
            const float * camera
        );

        void LogKept();

    public:

        TrackSight( const TrackSight & ) = delete;
        TrackSight & operator=( const TrackSight & ) = delete;

        static TrackSight & GetInstance();

        // 'cell_entry' is the entry of the culling grid the game is testing. True if the table
        // knows that its object is visible from 'camera'.
        [[nodiscard]] bool IsVisible(
            const void * cell_entry,
            const float * camera
        );

        void Stop();
    };
}
