// Minimal bgl Engine app: load a glTF model, orbit cleanly, and build a persistent retained SDF GUI.
// Run from the repository root:  ./build/Release/sample_01_hello_engine
#include <bgl/bgl.hpp>

class HelloEngine : public bgl::App {
public:
    void OnStart() override {
        bgl::gui::SetDefaultFont("sans");
        if (auto result = GetEngine().LoadModel("assets/ToyCar.glb"); !result) {
            bgl::gui::ShowMessage("Load Failed", result.error(), bgl::gui::MessageType::Error);
        }

        auto win = bgl::gui::CreateWindow("Hello bgl");
        auto sec = win.AddSection("Scene Controls", true);
        sec.AddSlider({
            .label = "Exposure",
            .min = 0.2f,
            .max = 4.0f,
            .bind = &GetEngine().Settings().exposure,
            .tooltip = "Adjust HDR camera exposure",
        });
        sec.AddToggle("Auto Orbit", autoOrbit_, "Continuously orbit the active camera");
        auto aboutBtn = sec.AddButton("About bgl GUI", [] {
            bgl::gui::ShowToast("bgl Engine GUI: frosted-glass SDF widgets & OS fonts");
            bgl::gui::ShowMessage("bgl Engine GUI",
                                  "Persistent frosted-glass SDF widgets with hover highlights and OS font discovery.");
        });
        aboutBtn.SetStyle({.cornerRadius = 8.0f});
    }

    void OnUpdate(float deltaTime) override {
        if (bgl::Input::IsKeyPressed(bgl::Key::Escape)) {
            Quit();
        }
        if (autoOrbit_) {
            GetEngine().GetCamera().Orbit(0.3f * deltaTime, 0.0f);
        }
    }

private:
    bool autoOrbit_{true};
};

BGL_RUN(HelloEngine)
