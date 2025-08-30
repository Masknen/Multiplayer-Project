//------------------------------------------------------------------------------
// spacegameapp.cc
// (C) 2022 Individual contributors, see AUTHORS file
//------------------------------------------------------------------------------
#include "config.h"
#include "spacegameapp.h"

#include <algorithm>
#include <cstring>
#include "imgui.h"
#include "render/renderdevice.h"
#include "render/shaderresource.h"
#include <vector>
#include "render/textureresource.h"
#include "render/model.h"
#include "render/cameramanager.h"
#include "render/lightserver.h"
#include "render/debugrender.h"
#include "core/random.h"
#include "render/input/inputserver.h"
#include "core/cvar.h"
#include "render/physics.h"
#include <chrono>
#include "spaceship.h"
#include "multiplayer.h";

using namespace Display;
using namespace Render;

namespace Game
{

//------------------------------------------------------------------------------
/**
*/
SpaceGameApp::SpaceGameApp()
{
    // empty
}

//------------------------------------------------------------------------------
/**
*/
SpaceGameApp::~SpaceGameApp()
{
	// empty
}

//------------------------------------------------------------------------------
/**
*/
bool
SpaceGameApp::Open()
{
	App::Open();
	this->window = new Display::Window;
    this->window->SetSize(1920/2, 1080);

    if (this->window->Open())
	{
		// set clear color to gray
		glClearColor(0.1f, 0.1f, 0.1f, 1.0f);

        RenderDevice::Init();

		// set ui rendering function
		this->window->SetUiRender([this]()
		{
			this->RenderUI();
		});
        
        return true;
	}
	return false;
}

//------------------------------------------------------------------------------
/**
*/
void
SpaceGameApp::Run()
{
    int w;
    int h;
    this->window->GetSize(w, h);
    glm::mat4 projection = glm::perspective(glm::radians(90.0f), float(w) / float(h), 0.01f, 1000.f);
    Camera* cam = CameraManager::GetCamera(CAMERA_MAIN);
    cam->projection = projection;

    // Setup skybox -----------------------------------------------------------
    std::vector<const char*> skybox
    {
        "assets/space/bg.png",
        "assets/space/bg.png",
        "assets/space/bg.png",
        "assets/space/bg.png",
        "assets/space/bg.png",
        "assets/space/bg.png"
    };
    TextureResourceId skyboxId = TextureResource::LoadCubemap("skybox", skybox, true);
    RenderDevice::SetSkybox(skyboxId);

    // load all resources -----------------------------------------------------
    ModelId models[6] = {
        LoadModel("assets/space/Asteroid_1.glb"),
        LoadModel("assets/space/Asteroid_2.glb"),
        LoadModel("assets/space/Asteroid_3.glb"),
        LoadModel("assets/space/Asteroid_4.glb"),
        LoadModel("assets/space/Asteroid_5.glb"),
        LoadModel("assets/space/Asteroid_6.glb")
    };
    Physics::ColliderMeshId colliderMeshes[6] = {
        Physics::LoadColliderMesh("assets/space/Asteroid_1_physics.glb"),
        Physics::LoadColliderMesh("assets/space/Asteroid_2_physics.glb"),
        Physics::LoadColliderMesh("assets/space/Asteroid_3_physics.glb"),
        Physics::LoadColliderMesh("assets/space/Asteroid_4_physics.glb"),
        Physics::LoadColliderMesh("assets/space/Asteroid_5_physics.glb"),
        Physics::LoadColliderMesh("assets/space/Asteroid_6_physics.glb")
    };

    std::vector<std::tuple<ModelId, Physics::ColliderId, glm::mat4>> asteroids;
    
    // Setup asteroids near ---------------------------------------------------
    for (int i = 0; i < 100; i++)
    {
        std::tuple<ModelId, Physics::ColliderId, glm::mat4> asteroid;
        size_t resourceIndex = (size_t)(Core::FastRandom() % 6);
        std::get<0>(asteroid) = models[resourceIndex];
        float span = 20.0f;
        glm::vec3 translation = glm::vec3(
            Core::RandomFloatNTP() * span,
            Core::RandomFloatNTP() * span,
            Core::RandomFloatNTP() * span
        );
        glm::vec3 rotationAxis = normalize(translation);
        float rotation = translation.x;
        glm::mat4 transform = glm::rotate(rotation, rotationAxis) * glm::translate(translation);
        std::get<1>(asteroid) = Physics::CreateCollider(colliderMeshes[resourceIndex], transform, 2);
        std::get<2>(asteroid) = transform;
        asteroids.push_back(asteroid);
    }

    // Setup asteroids far
    for (int i = 0; i < 50; i++)
    {
        std::tuple<ModelId, Physics::ColliderId, glm::mat4> asteroid;
        size_t resourceIndex = (size_t)(Core::FastRandom() % 6);
        std::get<0>(asteroid) = models[resourceIndex];
        float span = 80.0f;
        glm::vec3 translation = glm::vec3(
            Core::RandomFloatNTP() * span,
            Core::RandomFloatNTP() * span,
            Core::RandomFloatNTP() * span
        );
        glm::vec3 rotationAxis = normalize(translation);
        float rotation = translation.x;
        glm::mat4 transform = glm::rotate(rotation, rotationAxis) * glm::translate(translation);
        std::get<1>(asteroid) = Physics::CreateCollider(colliderMeshes[resourceIndex], transform);
        std::get<2>(asteroid) = transform;
        asteroids.push_back(asteroid);
    }

    // Setup lights ----------------------------------------------------------
    const int numLights = 40;
    Render::PointLightId lights[numLights];
    for (int i = 0; i < numLights; i++)
    {
        glm::vec3 translation = glm::vec3(
            Core::RandomFloatNTP() * 20.0f,
            Core::RandomFloatNTP() * 20.0f,
            Core::RandomFloatNTP() * 20.0f
        );
        glm::vec3 color = glm::vec3(
            Core::RandomFloat(),
            Core::RandomFloat(),
            Core::RandomFloat()
        );
        lights[i] = Render::LightServer::CreatePointLight(translation, color, Core::RandomFloat() * 4.0f, 1.0f + (15 + Core::RandomFloat() * 10.0f));
    }

    // Setup ENet -------------------------------------------------------------
    Net::Init();


    // Setup spaceship --------------------------------------------------------
    ShipManager::Create();
    
    


    std::clock_t c_start = std::clock();
    double dt = 0.01667f;

    Input::Keyboard* kbd = Input::GetDefaultKeyboard();
    // game loop --------------------------------------------------------------
    while (this->window->IsOpen())
    {
        auto timeStart = std::chrono::steady_clock::now();
		glClear(GL_DEPTH_BUFFER_BIT);
		glEnable(GL_DEPTH_TEST);
		glEnable(GL_CULL_FACE);
		glCullFace(GL_BACK);

        this->window->Update();

        if (kbd->pressed[Input::Key::Code::End])
        {
            ShaderResource::ReloadShaders();
        }

        Net::ClientUpdate(dt);
        ShipManager::UpdateClient(dt);

        ShipManager::Render();

        // Store all drawcalls in the render device
        for (auto const& asteroid : asteroids)
        {
            RenderDevice::Draw(std::get<0>(asteroid), std::get<2>(asteroid));
        }

        // Execute the entire rendering pipeline
        RenderDevice::Render(this->window, dt);

		// transfer new frame to window
		this->window->SwapBuffers();

        auto timeEnd = std::chrono::steady_clock::now();
        dt = std::min(0.04, std::chrono::duration<double>(timeEnd - timeStart).count());

        if (kbd->pressed[Input::Key::Code::Escape]) {
            Net::StopServer();
            this->Exit();
		}
	}
}

//------------------------------------------------------------------------------
/**
*/
void
SpaceGameApp::Exit()
{
    this->window->Close();
}

//------------------------------------------------------------------------------
/**
*/
void
SpaceGameApp::RenderUI()
{
	if (this->window->IsOpen())
	{
        ImGui::Begin("Debug");
        Core::CVar* r_draw_light_spheres = Core::CVarGet("r_draw_light_spheres");
        int drawLightSpheres = Core::CVarReadInt(r_draw_light_spheres);
        if (ImGui::Checkbox("Draw Light Spheres", (bool*)&drawLightSpheres))
            Core::CVarWriteInt(r_draw_light_spheres, drawLightSpheres);
        
        Core::CVar* r_draw_light_sphere_id = Core::CVarGet("r_draw_light_sphere_id");
        int lightSphereId = Core::CVarReadInt(r_draw_light_sphere_id);
        if (ImGui::InputInt("LightSphereId", (int*)&lightSphereId))
            Core::CVarWriteInt(r_draw_light_sphere_id, lightSphereId);

         ImGui::Separator();
         ImGui::Separator();
         ImGui::Separator();

        int index = Game::ShipManager::GetShipIndexForClientInput();
        if (ImGui::InputInt("Ship To Control", (int*)&index))
            Game::ShipManager::SetShipForClientInput(std::clamp(index, 0, 100));

        Core::CVar* r_show_snapshots = Core::CVarGet("r_show_snapshots");
        int showSnapshots = Core::CVarReadInt(r_show_snapshots);
        if (ImGui::Checkbox("Show all snapshots", (bool*)&showSnapshots))
            Core::CVarWriteInt(r_show_snapshots, showSnapshots);

        Core::CVar* r_show_latest_only = Core::CVarGet("r_show_latest_only");
        int showLatestOnly = Core::CVarReadInt(r_show_latest_only);
        if (ImGui::Checkbox("Show most recent snapshot", (bool*)&showLatestOnly))
            Core::CVarWriteInt(r_show_latest_only, showLatestOnly);

        Core::CVar* r_show_server_snapshot = Core::CVarGet("r_show_server_snapshot");
        int showServerSnapshot = Core::CVarReadInt(r_show_server_snapshot);
        if (ImGui::Checkbox("Show most recent server snapshot", (bool*)&showServerSnapshot))
            Core::CVarWriteInt(r_show_server_snapshot, showServerSnapshot);

         ImGui::Separator();

        // Check for choosing server or not
        if (!Net::IsStarted())
			ImGui::Checkbox("Is Server", &IsServer);
        
        // Button to start client or server
        if (!Net::IsStarted() && ImGui::Button("ENet Start")) {
            if (IsServer) {
                Net::StartServer();
            }
            else {
                Net::StartClient();
            }
        }

        // Button to stop
        if (Net::IsStarted() && IsServer && ImGui::Button("ENet Stop")) {
            Net::StopServer();
        }

        // Text field for IP address
        if (!IsServer && Net::IsStarted())
			ImGui::InputText("IP", Net::GetClientIP(), 20);
        // Text field for Port
        if (IsServer && !Net::IsStarted()) {
			ImGui::InputText("Port", Net::GetServerPort(), 5);
            memcpy(Net::GetClientPort(), Net::GetServerPort(), 5);
        }
        if (!IsServer && Net::IsStarted())
			ImGui::InputText("Port", Net::GetClientPort(), 5);

        // Connect button for client
		if (!IsServer && Net::IsStarted() && ImGui::Button("Connect")) {
            Net::Connect();
        }
        // Disconnect button for client
        if (!IsServer && Net::IsStarted() && ImGui::Button("Disconnect")) {
	        Net::Disconnect();
        }

        ImGui::Separator();

		// Display all received positions and rotations
        if (Net::IsStarted()) {
	        for (const auto & ship : Game::ShipManager::GetAllSpaceShips()) {
	            if (!ship.active) continue;
	            glm::vec3 pos = Net::GetLatestPositions()[ship.id.index].position;
	            glm::quat quat = Net::GetLatestPositions()[ship.id.index].orientation;

                unsigned t1 = Net::GetClientPreviousSnapshot()[ship.id.index].timeStamp;
                unsigned t2 = Net::GetLatestPositions()[ship.id.index].clientTimeStamp;
                int timeStamp = t1 - t2;

	            ImGui::Text("id:%d | %3.0f | %3.0f | %3.0f | TS dif between server & client: %i", ship.id.index, pos.x, pos.y, pos.z, timeStamp);
	            ImGui::Text("id:%d | %3.1f | %3.1f | %3.1f | %3.1f", ship.id.index, quat.x, quat.y, quat.z, quat.w);
                ImGui::Separator();
	        }
        }
        
        ImGui::End();

        Debug::DispatchDebugTextDrawing();
	}
}

} // namespace Game