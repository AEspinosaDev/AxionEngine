#include "Axion/Common/Logging.h"
#include "Axion/Core/Assets/AssetManager.h"
#include "Axion/Core/Assets/Materials/StandardPBRMaterial.h"
#include "Axion/Core/GUI/GUI.h"
#include "Axion/Core/Platform/Window.h"
#include "Axion/Core/Render/IRasterizer.h"
#include "Axion/Core/Scene/Entity.h"
#include "Axion/Core/Scene/Scene.h"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <random>
#include <string>
#include <vector>

USING_AXION_NAMESPACE

// Cascaded shadow maps test: a floor, boxes of different sizes scattered over it (some of them floating, to check the
// contact between caster and shadow) and a directional light. The menu drives the light and every shadow parameter,
// the camera flies with WASD and the mouse.

namespace {

constexpr float FLOOR_SIZE      = 200.0f; // createQuad has side 1
constexpr u32   BOX_COUNT       = 160;
constexpr float BOX_AREA        = 90.0f; // Half side of the square where the boxes are scattered
constexpr float BOX_FREE_RADIUS = 6.0f;  // No boxes around the initial camera
constexpr u32   BOX_SEED        = 7;     // Same layout in every run

constexpr float CAMERA_MOVE_SPEED  = 8.0f;   // Units per second
constexpr float CAMERA_FAST_FACTOR = 4.0f;   // While holding shift
constexpr float CAMERA_LOOK_SPEED  = 0.003f; // Radians per pixel
constexpr float CAMERA_MAX_PITCH   = 1.55f;  // Radians. Just below straight up or down

/// @brief Where the camera is and where it looks (radians).
struct CameraPose {
    Math::Vec3 position;
    float      yaw;
    float      pitch;
};

// In the middle of the map, slightly looking down. To change it: place the camera, press Copy pose in the menu and paste it here
constexpr CameraPose INITIAL_CAMERA_POSE = { { 0.0f, 3.0f, 0.0f }, 0.0f, -0.2f };

/**
 * @brief Fly camera: WASD moves it (Q/E down and up, shift faster) and dragging with the right mouse button looks around.
 * The input comes from ImGui, which knows when the menu owns it.
 */
class FlyCamera
{
public:
    /**
     * @param pose Initial pose.
     * @param transform Transform of the camera: it takes that pose.
     */
    FlyCamera( const CameraPose& pose, Core::Scene::TransformComponent& transform )
        : _yaw( pose.yaw )
        , _pitch( pose.pitch ) {
        transform.position( pose.position );
        transform.setRotation( getRotation() );
    }

    /**
     * @brief Applies the input of this frame. Call it between newGuiFrame and render.
     * @param transform Transform of the camera.
     * @param dt Delta time in seconds.
     */
    void update( Core::Scene::TransformComponent& transform, float dt ) {
        const ImGuiIO& io = ImGui::GetIO();

        if ( !io.WantCaptureMouse && ImGui::IsMouseDown( ImGuiMouseButton_Right ) )
        {
            _yaw -= io.MouseDelta.x * CAMERA_LOOK_SPEED;
            _pitch = Math::clamp( _pitch - io.MouseDelta.y * CAMERA_LOOK_SPEED, -CAMERA_MAX_PITCH, CAMERA_MAX_PITCH );
            transform.setRotation( getRotation() );
        }

        if ( io.WantCaptureKeyboard )
            return;

        const auto axis = []( ImGuiKey positive, ImGuiKey negative ) {
            return ( ImGui::IsKeyDown( positive ) ? 1.0f : 0.0f ) - ( ImGui::IsKeyDown( negative ) ? 1.0f : 0.0f );
        };

        const Math::Vec3 direction = transform.forward() * axis( ImGuiKey_W, ImGuiKey_S ) +
                                     transform.right() * axis( ImGuiKey_D, ImGuiKey_A ) +
                                     transform.up() * axis( ImGuiKey_E, ImGuiKey_Q );

        const float speed = CAMERA_MOVE_SPEED * ( io.KeyShift ? CAMERA_FAST_FACTOR : 1.0f );
        transform.translate( direction * speed * dt );
    }

    /// @param transform Transform of the camera.
    CameraPose getPose( const Core::Scene::TransformComponent& transform ) const {
        return { transform.getTranslation(), _yaw, _pitch };
    }

private:
    Math::Quat getRotation() const {
        return Math::Quat( Math::Vec3( _pitch, _yaw, 0.0f ) );
    }

    float _yaw   = 0.0f;
    float _pitch = 0.0f;
};

/// @brief Sun direction as the menu edits it: spherical angles in degrees.
struct SunAngles {
    float azimuth   = 35.0f; ///< Around the vertical axis
    float elevation = 40.0f; ///< Above the horizon
    bool  animate   = false; ///< Turns the azimuth over time
    float speed     = 10.0f; ///< Degrees per second while animated
};

/**
 * @brief Orients the light: its forward (-Z) goes from the sun to the scene.
 * @param angles Sun direction.
 * @param transform Transform of the light.
 */
void applySunAngles( const SunAngles& angles, Core::Scene::TransformComponent& transform ) {
    // Pitch below the horizon, then yaw around the vertical (same convention as the fly camera): never degenerate, even at 90 degrees
    transform.setRotation( Math::Quat( Math::Vec3( -Math::radians( angles.elevation ), Math::radians( angles.azimuth ), 0.0f ) ) );
}

/// @brief A CSM resolution and its label in the menu.
struct CSMResolution {
    const char*                 label;
    Core::Render::ShadowQuality quality;
};

constexpr CSMResolution CSM_RESOLUTIONS[] = {
    { "512", Core::Render::ShadowQuality::Low },
    { "1024", Core::Render::ShadowQuality::Medium },
    { "2048", Core::Render::ShadowQuality::High },
    { "4096", Core::Render::ShadowQuality::VeryHigh },
};

/**
 * @brief Float slider bound to a component property through its getter and setter.
 * @return True if the value changed this frame.
 */
template <typename Getter, typename Setter>
bool sliderProperty( const char* label, Getter get, Setter set, float min, float max, const char* format, ImGuiSliderFlags flags = 0 ) {
    float value = get();
    if ( !ImGui::SliderFloat( label, &value, min, max, format, flags ) )
        return false;
    set( value );
    return true;
}

/**
 * @brief Light, shadow and ambient parameters, and the pose of the camera.
 * @param rasterizer Its CSM resolution is switched by the menu (read every frame).
 * @param sun Light edited by the menu.
 * @param angles Sun direction edited by the menu.
 * @param env Ambient edited by the menu.
 * @param cameraPose Pose shown by the menu, ready to copy.
 */
void drawMenu( Core::Render::IRasterizer& rasterizer, Core::Scene::LightComponent& sun, SunAngles& angles, Core::Scene::EnvironmentComponent& env, const CameraPose& cameraPose ) {
    ImGui::Begin( "Cascaded Shadows" );
    ImGui::Text( "%.1f FPS", ImGui::GetIO().Framerate );

    // ---------------------------------------------------------------- Sun
    ImGui::SeparatorText( "Sun" );

    ImGui::SliderFloat( "Azimuth", &angles.azimuth, -180.0f, 180.0f, "%.1f deg" );
    ImGui::SliderFloat( "Elevation", &angles.elevation, 1.0f, 90.0f, "%.1f deg" );
    ImGui::Checkbox( "Animate azimuth", &angles.animate );
    if ( angles.animate )
        ImGui::SliderFloat( "Speed", &angles.speed, -90.0f, 90.0f, "%.0f deg/s" );

    sliderProperty( "Intensity", [&] { return sun.getIntensity(); }, [&]( float v ) { sun.setIntensity( v ); }, 0.0f, 200.0f, "%.1f lux" );

    Math::Vec3 color = sun.getColor();
    if ( ImGui::ColorEdit3( "Color", &color.x ) )
        sun.setColor( color );

    bool useTemperature = sun.usesTemperature();
    if ( ImGui::Checkbox( "Use temperature", &useTemperature ) )
        sun.setUseTemperature( useTemperature );
    if ( useTemperature )
        sliderProperty( "Temperature", [&] { return sun.getTemperature(); }, [&]( float v ) { sun.setTemperature( v ); }, 1000.0f, 12000.0f, "%.0f K" );

    // ---------------------------------------------------------------- Shadows
    ImGui::SeparatorText( "Shadows" );

    bool castShadows = sun.castsShadows();
    if ( ImGui::Checkbox( "Cast shadows", &castShadows ) )
        sun.setCastShadows( castShadows );

    // CSM resolution: a new one creates a new texture, the old one is freed by the GC
    auto        settings = rasterizer.getSettings();
    const char* current  = "?";
    for ( const auto& resolution : CSM_RESOLUTIONS )
    {
        if ( resolution.quality == settings.CSMQuality )
            current = resolution.label;
    }
    if ( ImGui::BeginCombo( "Resolution", current ) )
    {
        for ( const auto& resolution : CSM_RESOLUTIONS )
        {
            const bool selected = resolution.quality == settings.CSMQuality;
            if ( ImGui::Selectable( resolution.label, selected ) )
            {
                settings.CSMQuality = resolution.quality;
                rasterizer.setSettings( settings );
            }
            if ( selected )
                ImGui::SetItemDefaultFocus();
        }
        ImGui::EndCombo();
    }

    sliderProperty( "Distance", [&] { return sun.getShadowDistance(); }, [&]( float v ) { sun.setShadowDistance( v ); }, 5.0f, 500.0f, "%.0f", ImGuiSliderFlags_Logarithmic );
    ImGui::SetItemTooltip( "Shadows end here (clamped to the camera far plane)" );

    sliderProperty( "Split lambda", [&] { return sun.getCascadeSplitLambda(); }, [&]( float v ) { sun.setCascadeSplitLambda( v ); }, 0.0f, 1.0f, "%.2f" );
    ImGui::SetItemTooltip( "0 = uniform cascades, 1 = logarithmic (more resolution near the camera)" );

    sliderProperty( "Constant bias", [&] { return sun.getShadowBias(); }, [&]( float v ) { sun.setShadowBias( v ); }, 0.0f, 0.01f, "%.5f", ImGuiSliderFlags_Logarithmic | ImGuiSliderFlags_NoRoundToFormat );
    ImGui::SetItemTooltip( "Receiver depth bias, in cascade depth units (the slope bias is in the rasterizer)" );

    sliderProperty( "Normal offset", [&] { return sun.getShadowNormalOffset(); }, [&]( float v ) { sun.setShadowNormalOffset( v ); }, 0.0f, 5.0f, "%.2f texels" );
    ImGui::SetItemTooltip( "Receiver offset along its normal, in texels of its cascade" );

    // ---------------------------------------------------------------- Ambient
    ImGui::SeparatorText( "Ambient" );
    sliderProperty( "Ambient intensity", [&] { return env.getIntensity(); }, [&]( float v ) { env.setIntensity( v ); }, 0.0f, 2.0f, "%.2f" );

    // ---------------------------------------------------------------- Camera
    ImGui::SeparatorText( "Camera" );
    ImGui::TextDisabled( "WASD, Q/E, shift, right mouse to look" );

    // Ready to paste in INITIAL_CAMERA_POSE
    char pose[128];
    std::snprintf( pose, sizeof( pose ), "{ { %.4ff, %.4ff, %.4ff }, %.4ff, %.4ff }", cameraPose.position.x, cameraPose.position.y, cameraPose.position.z, cameraPose.yaw, cameraPose.pitch );
    ImGui::TextWrapped( "%s", pose );
    if ( ImGui::Button( "Copy pose" ) )
        ImGui::SetClipboardText( pose );

    ImGui::End();
}

/**
 * @brief Boxes scattered over the floor with a fixed seed: different footprints and heights, a third of them floating.
 * @param scene Scene that owns them.
 * @param cubeMesh createCube mesh (side 1, centered).
 * @param materials Picked at random for each box.
 */
void scatterBoxes( Core::Scene::Scene& scene, Core::Assets::MeshHandle cubeMesh, const std::vector<Core::Assets::MaterialHandle>& materials ) {
    std::mt19937                          rng( BOX_SEED );
    std::uniform_real_distribution<float> position( -BOX_AREA, BOX_AREA );
    std::uniform_real_distribution<float> footprint( 0.5f, 4.0f );
    std::uniform_real_distribution<float> height( 0.5f, 10.0f );
    std::uniform_real_distribution<float> lift( 0.5f, 6.0f );
    std::uniform_real_distribution<float> yaw( 0.0f, 2.0f * Math::PI );
    std::uniform_int_distribution<u32>    material( 0, (u32)materials.size() - 1 );
    std::bernoulli_distribution           floating( 0.33 );

    u32 created = 0;
    while ( created < BOX_COUNT )
    {
        // One draw per statement: the evaluation order of function arguments is unspecified, the layout must not depend on the compiler
        const float x = position( rng );
        const float z = position( rng );
        if ( x * x + z * z < BOX_FREE_RADIUS * BOX_FREE_RADIUS )
            continue;

        const Math::Vec3 size  = { footprint( rng ), height( rng ), footprint( rng ) };
        const float      base  = floating( rng ) ? lift( rng ) : 0.0f;
        const float      angle = yaw( rng );

        auto  entity = scene.createEntity( "Box_" + std::to_string( created ) );
        auto& t      = entity.getComponent<Core::Scene::TransformComponent>();
        t.position( { x, base + size.y * 0.5f, z } );
        t.setRotation( Math::Quat( Math::Vec3( 0.0f, angle, 0.0f ) ) );
        t.setScale( size );
        entity.addComponent<Core::Scene::MeshComponent>( cubeMesh, materials[material( rng )] );

        created++;
    }
}

} // namespace

int main() {

    try
    {
#ifdef AXION_DEBUG
        Logger::init( Logger::Level::Info, "CoreCSMTest.log" );
#endif

        Core::Platform::Window     wnd( { .platformType = Graphics::PlatformType::Win32,
                                          .name         = "CSM Test" } );
        Core::Assets::AssetManager assets;
        Core::Scene::Scene         scene( "CSMScene", &assets );

        Core::Render::RasterizerSettings rastDesc {};
        rastDesc.common.name             = "CSMRasterizer";
        rastDesc.common.selectedDeviceID = 0;
        rastDesc.common.flags |= Core::Render::RendererEnableGUI | Core::Render::RendererEnableTAA; // No TAA: shadow aliasing and acne stay visible
        rastDesc.CSMQuality = Core::Render::ShadowQuality::High;

        auto rasterizer = Core::Render::createRasterizer( &wnd, rastDesc );
        rasterizer->compileShaders();
        auto& rasterizerSettings = static_cast<Core::Render::IRasterizer&>( *rasterizer ); // The menu switches its CSM resolution

        // =================================================================================
        // 1. GEOMETRY
        // =================================================================================
        auto floorMeshHandle = assets.mesh( "Floor" ).createQuad();
        auto cubeMeshHandle  = assets.mesh( "Box" ).createCube();

        // =================================================================================
        // 2. MATERIALS
        // =================================================================================
        const auto createMaterial = [&assets]( const char* name, const Math::Vec3& albedo ) {
            auto handle   = assets.material( name ).create<Core::Assets::StandardPBRMaterial>();
            auto material = assets.getMaterial<Core::Assets::StandardPBRMaterial>( handle );
            material->setAlbedo( albedo );
            material->setMetallic( 0.0f );
            material->setRoughness( 0.8f );
            return handle;
        };

        auto floorMatHandle = createMaterial( "Floor", { 0.6f, 0.6f, 0.6f } );

        const std::vector<Core::Assets::MaterialHandle> boxMaterials = {
            createMaterial( "Terracotta", { 0.8f, 0.35f, 0.25f } ),
            createMaterial( "Sand", { 0.85f, 0.75f, 0.55f } ),
            createMaterial( "Teal", { 0.2f, 0.55f, 0.6f } ),
            createMaterial( "White", { 0.9f, 0.9f, 0.9f } ),
        };

        // =================================================================================
        // 3. SCENE SETUP (OBJECTS)
        // =================================================================================
        auto cameraEntity = scene.createEntity( "MainCamera" );
        cameraEntity.addComponent<Core::Scene::CameraComponent>();
        auto& camera = cameraEntity.getComponent<Core::Scene::CameraComponent>();
        camera.setExposureCompensation( 5.0f );
        camera.setNearPlane( 0.1f ); // The cascade splits start at the near plane: 0.01 would waste the first one
        FlyCamera flyCamera( INITIAL_CAMERA_POSE, cameraEntity.getComponent<Core::Scene::TransformComponent>() );

        // The quad lies on XY facing +Z: laid down on XZ facing up
        auto floorEntity = scene.createEntity( "Floor" );
        floorEntity.addComponent<Core::Scene::MeshComponent>( floorMeshHandle, floorMatHandle );
        auto& floorTransform = floorEntity.getComponent<Core::Scene::TransformComponent>();
        floorTransform.setRotation( Math::Quat( Math::Vec3( -0.5f * Math::PI, 0.0f, 0.0f ) ) );
        floorTransform.setScale( { FLOOR_SIZE, FLOOR_SIZE, 1.0f } );

        scatterBoxes( scene, cubeMeshHandle, boxMaterials );

        // =================================================================================
        // 4. LIGHTING SETUP (AMBIENT + SUN)
        // =================================================================================

        // A. Dim constant ambient: the shadows must stand out
        auto envEntity = scene.createEntity( "GlobalEnvironment" );
        envEntity.addComponent<Core::Scene::EnvironmentComponent>();
        auto& env = envEntity.getComponent<Core::Scene::EnvironmentComponent>();
        env.setActive( true );
        env.setSkyType( Core::Scene::EnvironmentComponent::SkyType::Constant );
        env.setSkyColor( { 0.35f, 0.45f, 0.6f } );
        env.setGroundColor( { 0.25f, 0.22f, 0.2f } );
        env.setIntensity( 0.3f );

        // B. Directional light with CSM
        auto sunEntity = scene.createEntity( "Sun" );
        sunEntity.addComponent<Core::Scene::LightComponent>();
        auto& sun = sunEntity.getComponent<Core::Scene::LightComponent>();
        sun.setType( Core::Scene::LightComponent::Type::Directional );
        sun.setIntensity( 50.0f );
        sun.setColor( { 1.0f, 1.0f, 1.0f } );
        sun.setUseTemperature( true );
        sun.setTemperature( 5500.0f );
        sun.setCastShadows( true );

        SunAngles sunAngles;
        auto&     sunTransform = sunEntity.getComponent<Core::Scene::TransformComponent>();
        applySunAngles( sunAngles, sunTransform );

        // Main Loop
        std::chrono::high_resolution_clock clock;
        auto                               t0 = clock.now();
        while ( !wnd.shouldClose() )
        {
            const auto t1 = clock.now();

            // Delta time in seconds (frame-rate independent camera and sun)
            const float dt = std::chrono::duration<float>( t1 - t0 ).count();
            t0             = t1;

            wnd.update();

            rasterizer->newGuiFrame();
            flyCamera.update( cameraEntity.getComponent<Core::Scene::TransformComponent>(), dt );
            drawMenu( rasterizerSettings, sun, sunAngles, env, flyCamera.getPose( cameraEntity.getComponent<Core::Scene::TransformComponent>() ) );

            if ( sunAngles.animate )
            {
                sunAngles.azimuth += sunAngles.speed * dt;
                sunAngles.azimuth = std::remainder( sunAngles.azimuth, 360.0f ); // Back to [-180, 180]
            }
            applySunAngles( sunAngles, sunTransform );

            rasterizer->render( scene, cameraEntity, dt );
        }
    } catch ( const std::exception& )
    {
        return EXIT_FAILURE;
    }
#ifdef AXION_DEBUG
    Axion::Logger::shutdown();
#endif

    return EXIT_SUCCESS;
}
