#include "stick_camera.h"

#include <cmath>
#include <cstring>

#include "core/log.h"
#include "game/addresses.h"
#include "subsystems/gamepad/gamepad.h"

namespace nfs5
{
    namespace math = stick_camera;

    namespace
    {
        namespace cam = game::camera;

        using ViewFn = void(__cdecl *)(int, float *, int);
        using CollideFn = void(__cdecl *)(int, float *);
        using GroundFn = float(__cdecl *)(const float *);
        using TransposeFn = void(__cdecl *)(const float *, float *);
        using TransformFn = void(__cdecl *)(int, const float *, const float *, float *);
        using MatrixFn = void(__thiscall *)(float *, const float *);

        // View filled by 'Game_CamView', in floats: position, rotation rows [right, up, forward], position
        // and transposed rotation for the way into the view, both again as a 4x4 matrix object.
        constexpr std::size_t VIEW_ROTATION = 0x03;
        constexpr std::size_t VIEW_INVERSE_POSITION = 0x0C;
        constexpr std::size_t VIEW_INVERSE = 0x0F;
        constexpr std::size_t VIEW_INVERSE_COPY = 0x18;
        constexpr std::size_t VIEW_MATRIX = 0x21;

        // Car object.
        constexpr std::size_t CAR_POSITION = 0x330;
        constexpr std::size_t CAR_RIGHT = 0x364;
        constexpr std::size_t CAR_UP = 0x370;
        constexpr std::size_t CAR_FORWARD = 0x37C;
        constexpr std::size_t CAR_HALF_SIZE = 0x3A8; // right, up, forward
        constexpr std::size_t CAR_GROUND = 0x41C; // height of the ground below the car

        constexpr float PIVOT_UP = 0.5f; // pivot above the position of the car, metres
        constexpr float TOP_ANGLE = 85.0f; // highest view from above, degrees
        constexpr float RELEASED = 0.15f; // stick let go after the camera key, share of the full way
        constexpr float LOW_ANGLE = -20.0f; // lowest view, only reached with the car in the air
        constexpr float GROUND_ROOM = 0.6f; // camera above the ground, the near plane is at 0.5 m
        constexpr float GROUND_LEAST = 0.35f; // never lower, also while the lift is still growing
        constexpr float LOOK_LIMIT = 80.0f; // inside views, up and down, degrees
        constexpr float HIDE_YAW = 45.0f; // inside views, from here on without the body of the driver
        constexpr float HIDE_DOWN = 40.0f;
        constexpr float TELEPORT = 20.0f; // metres in one frame
        constexpr std::uint32_t VIEW_OLD = 500; // milliseconds without a view, the listener then stays as the game has it

        // Input word of source type 0, it always reads as not pressed. Only in the table of the running race, the
        // controller menu and the profile keep what the player has bound.
        constexpr std::uint32_t LOOK_TAKEN = 0x100;

        const float * Floats(
            const std::uint8_t * object,
            std::size_t offset
        )
        {
            return reinterpret_cast<const float *>(object + offset);
        }


        const std::uint8_t * CameraBlock()
        {
            return hook::Ptr<const std::uint8_t>( game::var::CAMERA_BLOCKS );
        }


        const std::uint8_t * TargetCar()
        {
            return hook::Ref<const std::uint8_t *>( game::var::CAMERA_BLOCKS );
        }


        bool IsInside(
            std::int16_t type
        )
        {
            return type == 0 || type == 1 || type == 8 || type == 9;
        }


        bool IsOutside(
            std::int16_t type
        )
        {
            return type >= 2 && type <= 7;
        }


        // The stick turns the camera only in a race of one player, not in the menus and the replay.
        bool IsRaceView(
            std::int16_t type
        )
        {
            return (IsInside( type ) || IsOutside( type )) && hook::Ref<std::int32_t>( game::menu::FRONT_END ) == 0 &&
                hook::Ref<std::int32_t>( cam::REPLAY_STATE ) < 2 && hook::Ref<std::int32_t>( cam::COMM_MODE ) != 1;
        }


        // The rest of the view, as at the end of 'Game_CamView'.
        void RebuildView(
            float * view
        )
        {
            reinterpret_cast<TransposeFn>(cam::TRANSPOSE.m_Address.Get())( view + VIEW_ROTATION, view + VIEW_INVERSE );
            std::memcpy( view + VIEW_INVERSE_COPY, view + VIEW_INVERSE, 9 * sizeof( float ) );
            reinterpret_cast<MatrixFn>(cam::MATRIX_SET_ROTATION.m_Address.Get())( view + VIEW_MATRIX, view + VIEW_ROTATION );
            reinterpret_cast<MatrixFn>(cam::MATRIX_SET_POSITION.m_Address.Get())( view + VIEW_MATRIX, view );
            const float back[3] = { -view[0], -view[1], -view[2] };
            reinterpret_cast<TransformFn>(cam::TRANSFORM.m_Address.Get())( 1, back, view + VIEW_INVERSE, view + VIEW_INVERSE_POSITION );
        }
    }

    StickCamera & StickCamera::GetInstance()
    {
        static StickCamera instance;
        return instance;
    }


    void StickCamera::Reset()
    {
        m_State = {};
        m_Base = {};
        m_Valid = false;
        m_Type = -1;
        m_LastTime = 0;
        m_FrameTime = 0.0f;
        m_StickX = 0.0f;
        m_StickY = 0.0f;
        m_WallOffset[0] = 0.0f;
        m_WallOffset[1] = 0.0f;
        m_Lift = 0.0f;
        m_Behind = false;
        m_BehindCut = false;
        m_HideDriver = false;
        m_Turned = {};
        m_HeardType = -1;
    }


    bool StickCamera::CheckView()
    {
        const std::uint8_t * car = TargetCar();
        std::int16_t type = -1;
        std::memcpy( &type, CameraBlock() + cam::BLOCK_TYPE, sizeof( type ) );

        // Not in the menus and the replay. In a split screen the pad may belong to either player.
        const bool usable = m_ViewCall.IsApplied() && m_Allowed && car != nullptr && IsRaceView( type );

        if (!usable)
        {
            ReleaseLook();
            Reset();
            return false;
        }

        const float * position = Floats( car, CAR_POSITION );
        const float moved[3] = { position[0] - m_CarPosition[0], position[1] - m_CarPosition[1], position[2] - m_CarPosition[2] };

        if (!m_Valid || m_Type != type || math::Dot( moved, moved ) > TELEPORT * TELEPORT)
        {
            // Looking behind goes on in the next view.
            const bool behind = m_Behind;
            Reset();
            m_Valid = true;
            m_Type = type;
            m_Behind = behind;
            m_BehindCut = behind;
        }

        std::memcpy( m_CarPosition, position, sizeof( m_CarPosition ) );
        return true;
    }


    float StickCamera::BeginFrame(
        bool allowed,
        float raised
    )
    {
        m_Allowed = allowed;
        m_Raised = raised;

        if (!CheckView())
            return 0.0f;

        // Already here, so that the plugin leaves its effects out from the first frame of looking behind.
        ReadStick();
        return m_State.m_Weight;
    }


    // The look actions of the game (behind, left, right, forward) on the right stick do the same in fixed steps, the
    // camera takes the stick over from them. An axis bound to any other action belongs to the game, so that one movement
    // does not do two things. Every frame, the options menu of the race writes the table again.
    void StickCamera::CheckBindings(
        int device
    )
    {
        auto * actions = hook::Ptr<std::uint32_t>( cam::ACTION_BINDINGS );
        auto * look = actions + cam::LOOK_BINDING_FIRST;
        bool bound[2] = {};

        const auto scan = [&bound, look, device]( const std::uint32_t * words, std::size_t count )
        {
            for (std::size_t i = 0; i < count; ++i)
            {
                const int way = math::RightStickWay( words[i], device );

                if (way >= 0 && (words + i < look || words + i >= look + cam::LOOK_BINDING_COUNT))
                {
                    bound[way] = true;
                }
            }
        };

        scan( hook::Ptr<const std::uint32_t>( cam::PLAYER_BINDINGS ), cam::PLAYER_BINDING_COUNT );
        scan( actions, cam::ACTION_BINDING_COUNT );

        for (int i = 0; i < 2; ++i)
        {
            if (bound[i] == m_AxisBound[i])
                continue;

            m_AxisBound[i] = bound[i];
            LOG_INFO( "Stick camera: right stick {} is {}", i == 0 ? "left/right" : "up/down",
                bound[i] ? "bound to another action in the controller menu, the camera does not use it" : "free again" );
        }

        int taken = 0;

        for (std::size_t i = 0; i < cam::LOOK_BINDING_COUNT; ++i)
        {
            const int way = math::RightStickWay( look[i], device );

            if (way < 0 || bound[way])
                continue;

            m_LookWords[i] = look[i];
            look[i] = LOOK_TAKEN;
            ++taken;
        }

        if (taken != 0)
        {
            LOG_INFO( "Stick camera: {} look actions of the controller menu are on the right stick, the camera takes their place", taken );
        }
    }


    void StickCamera::ReleaseLook()
    {
        auto * look = hook::Ptr<std::uint32_t>( cam::ACTION_BINDINGS ) + cam::LOOK_BINDING_FIRST;

        for (std::size_t i = 0; i < cam::LOOK_BINDING_COUNT; ++i)
        {
            // Not when the game has written the table again meanwhile.
            if (m_LookWords[i] != 0 && look[i] == LOOK_TAKEN)
            {
                look[i] = m_LookWords[i];
            }

            m_LookWords[i] = 0;
        }
    }


    void StickCamera::UpdateBehind(
        float x,
        float y
    )
    {
        const bool behind = math::HoldBehind( m_Behind, x, y, m_Settings.m_LookBehind );

        if (behind != m_Behind)
        {
            LOG_TRACE( "Stick camera: look behind {}, type {} stick {:.2f} {:.2f}", behind ? "on" : "off", m_Type, x, y );
            m_Behind = behind;
            m_BehindCut = behind;

            // Both ways without a turn in between, a view turned before is over.
            m_State = {};
            m_Base = {};
            m_WallOffset[0] = 0.0f;
            m_WallOffset[1] = 0.0f;
            m_Lift = 0.0f;
            m_WaitRelease = !behind;
        }

        if (m_Behind)
        {
            m_State.m_Weight = 1.0f;
        }
    }


    void StickCamera::ReadStick()
    {
        // Once per frame, so that another plugin and the stick camera see the same.
        if (m_StickRead)
            return;

        m_StickRead = true;
        m_Paused = hook::Ref<std::int32_t>( game::var::RACE_PAUSED ) != 0 || hook::Ref<std::int32_t>( game::var::RACE_SUSPENDED ) != 0;
        m_StickX = 0.0f;
        m_StickY = 0.0f;
        float x = 0.0f;
        float y = 0.0f;
        int device = -1;

        if (!Gamepad::GetInstance().ReadRightStick( x, y, device ))
        {
            x = 0.0f;
            y = 0.0f;
            device = -1;
        }

        if (device >= 0)
        {
            CheckBindings( device );
        }

        y = m_AxisBound[1] ? 0.0f : y;

        if (!m_Paused)
        {
            UpdateBehind( x, y );
        }

        // On the way to looking behind the stick does not turn the view, nor does it change the height.
        const bool towards_behind = math::PointsBehind( x, y, m_Settings.m_LookBehind, math::BEHIND_PRESS_ANGLE );
        x = m_AxisBound[0] ? 0.0f : x;
        m_WaitRelease = m_WaitRelease && x * x + y * y > RELEASED * RELEASED;

        // The turned view stands still in the pause.
        if (m_Paused || m_WaitRelease || m_Behind || towards_behind)
            return;

        m_StickX = x;
        m_StickY = y;
    }


    // Walls and ground for the circling camera. Same wall checks as 'Game_CamView' [edge lines, walls], only their
    // sideways offset counts because 'Game_CamCollideWorld' mirrors the height. Both keep 1 m from the wall, so the
    // short smoothing does not let the camera through. 'Game_CamAvoidObjects' is not used, it keeps 1 m above every
    // surface nearby and that is too high for a view just above the road.
    void StickCamera::KeepClear(
        float * position,
        const std::uint8_t * car
    )
    {
        float checked[3] = { position[0], position[1], position[2] };
        reinterpret_cast<CollideFn>(cam::COLLIDE_EDGES.m_Address.Get())( 0, checked );
        checked[1] = position[1];
        reinterpret_cast<CollideFn>(cam::COLLIDE_WORLD.m_Address.Get())( 0, checked );

        const float offset[2] = { checked[0] - position[0], checked[2] - position[2] };
        const bool more = offset[0] * offset[0] + offset[1] * offset[1] >=
            m_WallOffset[0] * m_WallOffset[0] + m_WallOffset[1] * m_WallOffset[1];

        if (m_BehindCut)
        {
            m_WallOffset[0] = offset[0];
            m_WallOffset[1] = offset[1];
        }
        else if (m_FrameTime > 0.0f)
        {
            const float tau = more ? 0.04f : 0.2f;
            m_WallOffset[0] = math::Approach( m_WallOffset[0], offset[0], tau, m_FrameTime );
            m_WallOffset[1] = math::Approach( m_WallOffset[1], offset[1], tau, m_FrameTime );
        }

        // The view of the game at the end of the way back has its own checks.
        position[0] += m_WallOffset[0] * m_State.m_HomeLeft;
        position[2] += m_WallOffset[1] * m_State.m_HomeLeft;

        // Asked at the height of the ground below the car: with a bridge or a tunnel above, the nearest surface is
        // then the one the car drives on.
        const float car_ground = *Floats( car, CAR_GROUND );
        const float probe[3] = { position[0], car_ground, position[2] };
        const float ground = reinterpret_cast<GroundFn>(cam::GROUND_HEIGHT.m_Address.Get())( probe );
        const bool known = ground != 0.0f && std::fabs( ground - car_ground ) < 15.0f;
        const float need = known ? std::fmax( ground + GROUND_ROOM - position[1], 0.0f ) : 0.0f;

        if (m_BehindCut)
        {
            m_Lift = need;
        }
        else if (m_FrameTime > 0.0f)
        {
            m_Lift = math::Approach( m_Lift, need, need > m_Lift ? 0.05f : 0.2f, m_FrameTime );
        }

        position[1] += m_Lift * m_State.m_HomeLeft;

        if (known)
        {
            position[1] = std::fmax( position[1], ground + GROUND_LEAST );
        }

        math::AvoidCar( position, Floats( car, CAR_POSITION ), Floats( car, CAR_RIGHT ), Floats( car, CAR_UP ),
            Floats( car, CAR_FORWARD ), Floats( car, CAR_HALF_SIZE ), m_State.m_Weight );
    }


    // Same picture as with the look key of the game: the outside views stand in front of the car, the inside views look back
    // from the middle of the car. The game swings the inside views round and shows the steps of the simulation, here it is
    // one cut. Nothing depends on the view of the frame before.
    void StickCamera::LookBehind(
        float * view,
        const std::uint8_t * car
    )
    {
        float * rotation = view + VIEW_ROTATION;
        const float * car_position = Floats( car, CAR_POSITION );
        const float * car_forward = Floats( car, CAR_FORWARD );

        if (IsInside( m_Type ))
        {
            m_HideDriver = m_Type <= 1;

            // Not when the view already looks back, by a look key on another button or as 'ShotgunCam' does.
            if (math::Dot( rotation + 6, car_forward ) > 0.0f)
            {
                math::LookAround( rotation, 180.0f, 0.0f );
            }

            if (m_Type <= 1)
            {
                const float * right = Floats( car, CAR_RIGHT );
                const float d[3] = { view[0] - car_position[0], view[1] - car_position[1], view[2] - car_position[2] };
                const float side = math::Dot( d, right );

                for (int i = 0; i < 3; ++i)
                {
                    view[i] -= right[i] * side;
                }
            }

            RebuildView( view );
            m_BehindCut = false;
            return;
        }

        m_HideDriver = false;
        const float pivot[3] = { car_position[0], car_position[1] + PIVOT_UP, car_position[2] };
        const float to_car[3] = { pivot[0] - view[0], pivot[1] - view[1], pivot[2] - view[2] };
        const float along = std::fmax( math::Dot( to_car, rotation + 6 ), 0.5f );
        float look[3] = {};

        for (int i = 0; i < 3; ++i)
        {
            look[i] = view[i] + rotation[6 + i] * along;
        }

        float block[3] = {};
        std::memcpy( block, Floats( CameraBlock(), cam::BLOCK_POSITION ), sizeof( block ) );
        block[1] += m_Raised;
        float position[3] = {};
        math::BehindBase( m_Base, pivot, block, car_forward, m_Paused ? 0.0f : m_FrameTime, position );
        math::AimAgain( rotation, look, view, position );
        math::Orbit( pivot, position, look, rotation, 180.0f, 0.0f );
        const float wanted[3] = { position[0], position[1], position[2] };
        KeepClear( position, car );
        math::AimAgain( rotation, look, wanted, position );
        std::memcpy( view, position, sizeof( position ) );
        RebuildView( view );
        m_BehindCut = false;
    }


    void StickCamera::Turn(
        float * view,
        const std::uint8_t * car
    )
    {
        math::Params params;
        params.m_Speed = m_Settings.m_Speed;
        params.m_HeightShare = m_Settings.m_HeightSpeed * 0.01f;
        params.m_InvertY = m_Settings.m_InvertY;
        params.m_Return = m_Settings.m_Return;
        params.m_ReturnDelay = m_Settings.m_ReturnDelay;
        const float step = m_Paused && m_State.m_Home < 0.0f ? 0.0f : m_FrameTime;
        float * rotation = view + VIEW_ROTATION;

        if (IsInside( m_Type ))
        {
            math::Step( m_State, params, m_StickX, m_StickY, -LOOK_LIMIT, LOOK_LIMIT, step );
            math::LookAround( rotation, m_State.m_Yaw, m_State.m_Pitch );
            m_HideDriver = m_Type <= 1 && (std::fabs( m_State.m_Yaw ) > HIDE_YAW || m_State.m_Pitch < -HIDE_DOWN);
            RebuildView( view );
            return;
        }

        m_HideDriver = false;
        const float * car_position = Floats( car, CAR_POSITION );
        const float pivot[3] = { car_position[0], car_position[1] + PIVOT_UP, car_position[2] };

        // Point the game looks at, on the line of sight beside the car [about 1.3 m above it].
        const float to_car[3] = { pivot[0] - view[0], pivot[1] - view[1], pivot[2] - view[2] };
        const float along = std::fmax( math::Dot( to_car, rotation + 6 ), 0.5f );
        float look[3] = {};

        for (int i = 0; i < 3; ++i)
        {
            look[i] = view[i] + rotation[6 + i] * along;
        }

        // Distance of the chosen view: the position of the game before its wall checks, else a wall behind the car
        // would also pull the camera in when it stands in front of the car.
        float block[3] = {};
        std::memcpy( block, Floats( CameraBlock(), cam::BLOCK_POSITION ), sizeof( block ) );
        block[1] += m_Raised;
        float position[3] = {};
        math::Steady( m_Base, pivot, view, block, Floats( car, CAR_FORWARD ), m_State.m_Weight, step, position );
        math::AimAgain( rotation, look, view, position );

        // As far as the setting allows, but not below the road and not over the top. The view of the game itself is always
        // allowed.
        const float d[3] = { position[0] - pivot[0], position[1] - pivot[1], position[2] - pivot[2] };
        const float distance = std::fmax( std::sqrt( math::Dot( d, d ) ), 0.5f );
        const float elevation = math::Elevation( position, pivot );
        const float view_up = std::asin( math::Clamp( rotation[7], -1.0f, 1.0f ) ) * math::DEGREES;
        const float road = math::Clamp( (*Floats( car, CAR_GROUND ) + GROUND_ROOM - pivot[1]) / distance, -1.0f, 1.0f );
        const float lowest = std::fmax( std::asin( road ) * math::DEGREES, LOW_ANGLE );
        const float range = m_Settings.m_HeightRange;
        const float max_pitch = std::fmax( std::fmin( elevation - lowest, range ), 0.0f );
        const float min_pitch = std::fmin( std::fmax( std::fmax( elevation - TOP_ANGLE, -88.0f - view_up ), -range ), 0.0f );
        math::Step( m_State, params, m_StickX, m_StickY, min_pitch, max_pitch, step );

        // Just back at the view of the game, it stays as it is.
        if (math::AtRest( m_State ))
            return;

        math::Orbit( pivot, position, look, rotation, m_State.m_Yaw, m_State.m_Pitch );
        const float wanted[3] = { position[0], position[1], position[2] };
        KeepClear( position, car );
        math::AimAgain( rotation, look, wanted, position );
        std::memcpy( view, position, sizeof( position ) );
        RebuildView( view );
    }


    void StickCamera::OnView(
        float * view
    )
    {
        const bool usable = CheckView();

        if (usable)
        {
            LARGE_INTEGER now = {};
            LARGE_INTEGER frequency = {};
            ::QueryPerformanceCounter( &now );
            ::QueryPerformanceFrequency( &frequency );
            m_FrameTime = m_LastTime == 0 ? 0.0f : math::Clamp( static_cast<float>(static_cast<double>(now.QuadPart - m_LastTime) /
                static_cast<double>(frequency.QuadPart)), 0.0f, 0.1f );
            m_LastTime = now.QuadPart;
            ReadStick();
            float before[VIEW_INVERSE_POSITION] = {}; // position and rotation
            std::memcpy( before, view, sizeof( before ) );

            if (m_Behind)
            {
                LookBehind( view, TargetCar() );
            }
            else if (math::AtRest( m_State ) && !math::Touched( m_StickX, m_StickY ))
            {
                // Nothing to do, the view of the game stays exactly as it is.
                m_HideDriver = false;
                m_Base = {};
                m_WallOffset[0] = 0.0f;
                m_WallOffset[1] = 0.0f;
                m_Lift = 0.0f;
            }
            else
            {
                Turn( view, TargetCar() );

                if (const std::uint32_t tick = ::GetTickCount(); tick - m_TraceTick >= 1000)
                {
                    m_TraceTick = tick;
                    LOG_TRACE( "Stick camera: type {} stick {:.2f} {:.2f} yaw {:.1f} pitch {:.1f} weight {:.2f} wall {:.2f} {:.2f} lift {:.2f} at {:.1f} {:.1f} {:.1f}",
                        m_Type, m_StickX, m_StickY, m_State.m_Yaw, m_State.m_Pitch, m_State.m_Weight, m_WallOffset[0], m_WallOffset[1],
                        m_Lift, view[0], view[1], view[2] );
                }
            }

            if (std::memcmp( before, view, sizeof( before ) ) != 0)
            {
                const float * car = Floats( TargetCar(), CAR_POSITION );
                const float pivot[3] = { car[0], car[1] + PIVOT_UP, car[2] };
                m_Turned = math::Compare( before, view, IsOutside( m_Type ) ? pivot : nullptr );
            }
            else
            {
                m_Turned = {};
            }

            m_ViewTick = ::GetTickCount();
        }

        // Another plugin sets these again every frame.
        m_Allowed = true;
        m_Raised = 0.0f;
        m_StickRead = false;
    }


    // The game puts the listener at the place and the axes of its camera block and knows nothing of the turned picture. It
    // gets the same change as the view, measured on the view itself: so it does not matter that the picture and the steps
    // of the simulation are a moment apart, and with the stick at rest the listener stays exactly as the game has it.
    void StickCamera::OnListener(
        float * listener
    )
    {
        const std::uint8_t * car = TargetCar();
        std::int16_t type = -1;
        std::memcpy( &type, CameraBlock() + cam::BLOCK_TYPE, sizeof( type ) );
        const std::uint32_t tick = ::GetTickCount();

        if (!m_Valid || car == nullptr || !IsRaceView( type ) || tick - m_ViewTick > VIEW_OLD)
        {
            m_Heard = {};
            m_HeardType = -1;
            return;
        }

        math::Turned target = m_Turned;

        if (type != m_Type)
        {
            // The camera key was pressed and the new view is not drawn yet, its shift is not known.
            std::memset( target.m_Shift, 0, sizeof( target.m_Shift ) );
        }

        if (m_HeardType != type)
        {
            // The game cuts as well.
            m_Heard = target;
        }
        else
        {
            math::Follow( m_Heard, target, math::LISTEN_TICK );
        }

        m_HeardType = type;

        if (math::Straight( m_Heard ))
            return;

        const float * position = Floats( car, CAR_POSITION );
        const float pivot[3] = { position[0], position[1] + PIVOT_UP, position[2] };
        const float from[3] = { listener[0] - position[0], listener[1] - position[1], listener[2] - position[2] };
        math::TurnListener( m_Heard, IsOutside( type ) ? pivot : nullptr, listener );
        RebuildView( listener );

        if (tick - m_HeardTraceTick >= 1000)
        {
            m_HeardTraceTick = tick;
            const float to[3] = { listener[0] - position[0], listener[1] - position[1], listener[2] - position[2] };
            LOG_TRACE( "Stick camera: listener type {} turned {:.0f} of {:.0f} degrees, shift {:.2f} {:.2f} {:.2f}, from the car {:.1f} m [game {:.1f} m]",
                type, 2.0f * std::acos( std::fmin( std::fabs( m_Heard.m_Quat[3] ), 1.0f ) ) * math::DEGREES,
                2.0f * std::acos( std::fmin( std::fabs( target.m_Quat[3] ), 1.0f ) ) * math::DEGREES,
                m_Heard.m_Shift[0], m_Heard.m_Shift[1], m_Heard.m_Shift[2], std::sqrt( math::Dot( to, to ) ), std::sqrt( math::Dot( from, from ) ) );
        }
    }


    void __cdecl StickCamera::ListenerHook(
        int player,
        float * listener,
        const float ** velocity
    )
    {
        using ListenerFn = void(__cdecl *)(int, float *, const float **);
        StickCamera & self = GetInstance();
        reinterpret_cast<ListenerFn>(self.m_ListenerCall.GetOriginalTarget())( player, listener, velocity );

        if (player == 0)
        {
            self.OnListener( listener );
        }
    }


    void __cdecl StickCamera::ViewHook(
        int player,
        float * view,
        int mirror
    )
    {
        StickCamera & self = GetInstance();
        reinterpret_cast<ViewFn>(self.m_ViewCall.GetOriginalTarget())( player, view, mirror );

        // The rear view mirror and the second player keep the camera of the game.
        if (player == 0 && mirror != 1)
        {
            self.OnView( view );
        }
    }


    // The camera key first puts a view turned by the stick back and only then changes to the next one. Where the stick has
    // nothing turned (also in a replay, a split screen or with the camera of another plugin) the press goes to the game.
    void __cdecl StickCamera::CycleHook(
        int player
    )
    {
        StickCamera & self = GetInstance();

        if (player == 0 && self.m_Valid && math::CanGoHome( self.m_State ))
        {
            LOG_TRACE( "Stick camera: camera key puts the view back, yaw {:.1f} pitch {:.1f}", self.m_State.m_Yaw, self.m_State.m_Pitch );
            math::GoHome( self.m_State );
            self.m_WaitRelease = true;
            return;
        }

        using CycleFn = void(__cdecl *)(int);
        reinterpret_cast<CycleFn>(self.m_CycleCall.GetOriginalTarget())( player );
    }


    // In the inside view the game leaves out the body, arms and hands of the driver while a look key is held. The
    // same for the stick, else the view would go through the body.
    void __fastcall StickCamera::DrawHook(
        void * object,
        void *,
        int argument
    )
    {
        StickCamera & self = GetInstance();

        if (!self.m_HideDriver)
        {
            self.m_DrawHook->thiscall< void >( object, argument );
            return;
        }

        auto & held = hook::Ref<std::int32_t>( cam::LOOK_KEY_HELD );
        const std::int32_t saved = held;
        held = 1;
        self.m_DrawHook->thiscall< void >( object, argument );
        held = saved;
    }


    bool StickCamera::Install(
        const StickCameraSettings & settings
    )
    {
        m_Settings = settings;

        if (!settings.m_Enabled)
        {
            LOG_INFO( "Stick camera: off by config" );
            return true;
        }

        for (const game::Site & site : { cam::COLLIDE_EDGES, cam::COLLIDE_WORLD, cam::GROUND_HEIGHT, cam::TRANSPOSE, cam::TRANSFORM,
            cam::MATRIX_SET_ROTATION, cam::MATRIX_SET_POSITION, cam::VIEW_CALL })
        {
            if (!hook::MatchBytes( site.m_Address, site.m_Signature ))
            {
                LOG_WARN( "Stick camera: code at {:08X} differs from v3.5 (another camera patch?), skipped", site.m_Address.Link() );
                return false;
            }
        }

        // The call and not the function is redirected, so a plugin that hooks 'Game_CamView' itself still works and
        // the stick turns the view after it.
        if (!m_ViewCall.Apply( "StickCameraView", cam::VIEW_CALL.m_Address, reinterpret_cast<void *>(&ViewHook) ))
            return false;

        // Also the call only, 'lfsp.asi' hooks the function and gets the presses that are left.
        if (!hook::MatchBytes( cam::CYCLE_CALL.m_Address, cam::CYCLE_CALL.m_Signature ) ||
            !m_CycleCall.Apply( "StickCameraKey", cam::CYCLE_CALL.m_Address, reinterpret_cast<void *>(&CycleHook) ))
        {
            LOG_WARN( "Stick camera: the camera key changes the view at once, also when it is turned" );
        }

        // Here too, 'lfsp.asi' hooks the function for the sound of the track cameras.
        if (!settings.m_Sound)
        {
            LOG_INFO( "Stick camera: the sound does not turn with the view, by config" );
        }
        else if (!hook::MatchBytes( cam::LISTENER_SITE.m_Address, cam::LISTENER_SITE.m_Signature ) ||
            !m_ListenerCall.Apply( "StickCameraSound", cam::LISTENER_SITE.m_Address + cam::LISTENER_CALL, reinterpret_cast<void *>(&ListenerHook) ))
        {
            LOG_WARN( "Stick camera: the sound does not turn with the view, the code of the listener differs" );
        }

        m_DrawHook = hook::CreateInline( "StickCameraDraw", cam::OBJECT_DRAW.m_Address, cam::OBJECT_DRAW.m_Signature,
            reinterpret_cast<void *>(&DrawHook) );

        if (!m_DrawHook)
        {
            LOG_WARN( "Stick camera: the driver stays visible when the inside view is turned" );
        }

        LOG_INFO( "Stick camera: installed, right stick of the gamepad turns the race camera" );
        return true;
    }


    void StickCamera::Uninstall()
    {
        m_ViewCall.Restore();
        m_CycleCall.Restore();
        m_ListenerCall.Restore();
        m_DrawHook.reset();
        ReleaseLook();
        Reset();
    }
}


// For other camera plugins ['lfsp.asi'], see 'StickCamera::BeginFrame'. Call it on the game thread.
extern "C" __declspec(dllexport) float __cdecl NFS5E_StickCamera(
    int allowed,
    float raised
)
{
    return nfs5::StickCamera::GetInstance().BeginFrame( allowed != 0, raised );
}
