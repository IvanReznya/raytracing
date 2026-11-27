#pragma once
#include "geometry/raytracing.h"
#include "geometry_qt/image_adapter.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFileDialog>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QMainWindow>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <atomic>
#include <chrono>
#include <functional>
#include <thread>

inline QPointF mousePosition(QMouseEvent *e) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return e->position();
#else
    return e->localPos();
#endif
}
inline void ensure(bool value, const char *message) {
    if (!value)
        throw std::runtime_error(message);
}

class RenderCanvas : public QWidget {
  public:
    QImage image;
    bool dragging = false;
    QPointF last;
    std::function<void(double, double)> orbit;
    std::function<void(double)> zoom;
    explicit RenderCanvas(QWidget *parent = nullptr) : QWidget(parent) {
        setMinimumSize(580, 420);
        setCursor(Qt::OpenHandCursor);
    }

  protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);
        p.fillRect(rect(), QColor("#152033"));
        if (image.isNull()) {
            p.setPen(QColor("#e2e8f0"));
            p.drawText(rect(), Qt::AlignCenter, "Строится изображение…");
            return;
        }
        auto size = image.size().scaled(this->size(), Qt::KeepAspectRatio);
        QRect target(QPoint((width() - size.width()) / 2, (height() - size.height()) / 2), size);
        p.setRenderHint(QPainter::SmoothPixmapTransform);
        p.drawImage(target, image);
    }
    void mousePressEvent(QMouseEvent *e) override {
        if (e->button() == Qt::LeftButton) {
            dragging = true;
            last = mousePosition(e);
            setCursor(Qt::ClosedHandCursor);
        }
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        if (!dragging || !(e->buttons() & Qt::LeftButton))
            return;
        auto current = mousePosition(e), delta = current - last;
        last = current;
        if (orbit)
            orbit(delta.x() * 0.008, delta.y() * 0.006);
    }
    void mouseReleaseEvent(QMouseEvent *) override {
        dragging = false;
        setCursor(Qt::OpenHandCursor);
    }
    void wheelEvent(QWheelEvent *e) override {
        if (zoom)
            zoom(std::exp(-e->angleDelta().y() * 0.001));
        e->accept();
    }
};

class TaskWindow : public QMainWindow {
  public:
    geometry::Scene scene = geometry::demoScene();
    geometry::Camera camera;
    RenderCanvas *canvas = new RenderCanvas;
    QCheckBox *autoRender = new QCheckBox("Автопересчёт"), *shadows = new QCheckBox("Тени"),
              *reflections = new QCheckBox("Отражения"),
              *antialias = new QCheckBox("Сглаживание 2 × 2");
    QSlider *brightness = new QSlider(Qt::Horizontal);
    QSlider *depth = new QSlider(Qt::Horizontal);
    QComboBox *quality = new QComboBox, *lightChoice = new QComboBox;
    QDoubleSpinBox *lightX = new QDoubleSpinBox, *lightY = new QDoubleSpinBox,
                   *lightZ = new QDoubleSpinBox, *lightPower = new QDoubleSpinBox;
    QLabel *status = new QLabel, *exposureText = new QLabel, *depthText = new QLabel;
    QPushButton *addLight = nullptr, *removeLight = nullptr;
    QTimer debounce;
    std::thread worker;
    std::atomic<bool> cancel{false};
    bool rendering = false, pending = false;
    int renderCount = 0;

    TaskWindow() {
        setWindowTitle("Трассировка лучей");
        auto *central = new QWidget;
        auto *horizontal = new QHBoxLayout(central);
        auto *view = new QVBoxLayout;
        view->addWidget(canvas, 1);
        auto *caption =
            new QLabel("Левая кнопка мыши — поворот камеры по двум осям. Колесо — приближение.");
        caption->setWordWrap(true);
        view->addWidget(caption);
        horizontal->addLayout(view, 1);
        auto *panel = new QWidget;
        panel->setMinimumWidth(300);
        panel->setMaximumWidth(340);
        auto *controls = new QVBoxLayout(panel);
        auto *title = new QLabel("Трассировка лучей");
        title->setStyleSheet("font-size:20px;font-weight:600;");
        controls->addWidget(title);
        auto *description = new QLabel("Сфера, куб и плоскость\nЛамберт, тени и отражения");
        description->setWordWrap(true);
        controls->addWidget(description);
        autoRender->setChecked(true);
        shadows->setChecked(true);
        reflections->setChecked(true);
        controls->addWidget(autoRender);
        auto *effects = new QHBoxLayout;
        effects->addWidget(shadows);
        effects->addWidget(reflections);
        controls->addLayout(effects);
        controls->addWidget(antialias);
        brightness->setRange(0, 250);
        brightness->setValue(100);
        controls->addWidget(exposureText);
        controls->addWidget(brightness);
        depth->setRange(0, 6);
        depth->setValue(4);
        controls->addWidget(depthText);
        controls->addWidget(depth);
        quality->addItems({"Быстро: 320 × 208", "Обычно: 640 × 416", "Подробно: 1000 × 650"});
        quality->setCurrentIndex(1);
        controls->addWidget(quality);
        controls->addWidget(new QLabel("Источники света"));
        controls->addWidget(lightChoice);
        auto *coordinates = new QGridLayout;
        int row = 0;
        for (auto entry : {std::pair<const char *, QDoubleSpinBox *>{"X", lightX},
                           {"Y", lightY},
                           {"Z", lightZ}}) {
            entry.second->setRange(-12, 12);
            entry.second->setDecimals(2);
            entry.second->setSingleStep(.25);
            coordinates->addWidget(new QLabel(entry.first), row, 0);
            coordinates->addWidget(entry.second, row, 1);
            ++row;
        }
        lightPower->setRange(0, 250);
        lightPower->setValue(65);
        lightPower->setSingleStep(5);
        coordinates->addWidget(new QLabel("Мощность"), row, 0);
        coordinates->addWidget(lightPower, row, 1);
        controls->addLayout(coordinates);
        auto *lightButtons = new QHBoxLayout;
        addLight = new QPushButton("Добавить свет");
        removeLight = new QPushButton("Удалить свет");
        lightButtons->addWidget(addLight);
        lightButtons->addWidget(removeLight);
        controls->addLayout(lightButtons);
        auto *renderButton = new QPushButton("Рассчитать");
        controls->addWidget(renderButton);
        auto *resetButton = new QPushButton("Сбросить сцену");
        controls->addWidget(resetButton);
        auto *saveButton = new QPushButton("Сохранить PNG");
        controls->addWidget(saveButton);
        status->setWordWrap(true);
        controls->addWidget(status);
        controls->addStretch();
        horizontal->addWidget(panel);
        setCentralWidget(central);

        debounce.setSingleShot(true);
        debounce.setInterval(120);
        connect(&debounce, &QTimer::timeout, this, [this]() { requestRender(); });
        connect(renderButton, &QPushButton::clicked, this, [this]() { requestRender(); });
        connect(autoRender, &QCheckBox::toggled, this, [this](bool enabled) {
            if (enabled)
                markChanged();
            else {
                debounce.stop();
                pending = false;
                if (rendering)
                    cancel.store(true);
            }
        });
        for (auto *box : {shadows, reflections, antialias})
            connect(box, &QCheckBox::toggled, this, [this]() { markChanged(); });
        connect(brightness, &QSlider::valueChanged, this, [this]() {
            updateLabels();
            markChanged();
        });
        connect(depth, &QSlider::valueChanged, this, [this]() {
            updateLabels();
            markChanged();
        });
        connect(quality, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                [this]() { markChanged(); });
        connect(lightChoice, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
                [this]() { loadLight(); });
        for (auto *spin : {lightX, lightY, lightZ, lightPower})
            connect(spin, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this,
                    [this]() { editLight(); });
        connect(addLight, &QPushButton::clicked, this, [this]() {
            if (scene.lights.size() >= 8)
                return;
            geometry::Light light;
            light.position = {3.5, 4, 2};
            light.color = {.75, .85, 1};
            light.intensity = 40;
            scene.lights.push_back(light);
            refreshLights(int(scene.lights.size()) - 1);
            markChanged();
        });
        connect(removeLight, &QPushButton::clicked, this, [this]() {
            int index = lightChoice->currentIndex();
            if (index < 0)
                return;
            scene.lights.erase(scene.lights.begin() + index);
            refreshLights(std::max(0, index - 1));
            markChanged();
        });
        connect(resetButton, &QPushButton::clicked, this, [this]() {
            scene = geometry::demoScene();
            camera = {};
            refreshLights(0);
            {
                QSignalBlocker a(brightness), b(depth), c(shadows), d(reflections), e(antialias);
                brightness->setValue(100);
                depth->setValue(4);
                shadows->setChecked(true);
                reflections->setChecked(true);
                antialias->setChecked(false);
            }
            updateLabels();
            markChanged();
        });
        connect(saveButton, &QPushButton::clicked, this, [this]() {
            if (canvas->image.isNull())
                return;
            QString file = QFileDialog::getSaveFileName(this, "Сохранить изображение",
                                                        "raytracing.png", "PNG (*.png)");
            if (!file.isEmpty() && !canvas->image.save(file, "PNG"))
                QMessageBox::warning(this, "Сохранение", "Не удалось сохранить PNG.");
        });
        canvas->orbit = [this](double yaw, double pitch) {
            camera.yaw = std::remainder(camera.yaw + yaw, 6.283185307179586);
            camera.pitch = std::clamp(camera.pitch + pitch, 0.04, 1.35);
            markChanged();
        };
        canvas->zoom = [this](double factor) {
            camera.distance = std::clamp(camera.distance * factor, 3.5, 15.);
            markChanged();
        };
        refreshLights(0);
        updateLabels();
        debounce.start(0);
    }
    ~TaskWindow() override {
        debounce.stop();
        cancel.store(true);
        if (worker.joinable())
            worker.join();
    }
    void updateLabels() {
        exposureText->setText(QString("Яркость: %1%").arg(brightness->value()));
        depthText->setText(QString("Глубина отражений: %1").arg(depth->value()));
    }
    void refreshLights(int selected) {
        {
            QSignalBlocker blocker(lightChoice);
            lightChoice->clear();
            for (size_t i = 0; i < scene.lights.size(); ++i)
                lightChoice->addItem(QString("Источник %1").arg(qulonglong(i + 1)));
            lightChoice->setCurrentIndex(
                scene.lights.empty() ? -1 : std::min(selected, int(scene.lights.size()) - 1));
        }
        loadLight();
        addLight->setEnabled(scene.lights.size() < 8);
        removeLight->setEnabled(!scene.lights.empty());
    }
    void loadLight() {
        int index = lightChoice->currentIndex();
        bool exists = index >= 0 && index < int(scene.lights.size());
        for (auto *spin : {lightX, lightY, lightZ, lightPower})
            spin->setEnabled(exists);
        if (!exists)
            return;
        auto light = scene.lights[size_t(index)];
        QSignalBlocker x(lightX), y(lightY), z(lightZ), power(lightPower);
        lightX->setValue(light.position.x);
        lightY->setValue(light.position.y);
        lightZ->setValue(light.position.z);
        lightPower->setValue(light.intensity);
    }
    void editLight() {
        int index = lightChoice->currentIndex();
        if (index < 0 || index >= int(scene.lights.size()))
            return;
        auto &light = scene.lights[size_t(index)];
        light.position = {lightX->value(), lightY->value(), lightZ->value()};
        light.intensity = lightPower->value();
        markChanged();
    }
    geometry::RenderSettings settings() const {
        geometry::RenderSettings s;
        int index = quality->currentIndex();
        s.width = index == 0 ? 320 : index == 1 ? 640 : 1000;
        s.height = index == 0 ? 208 : index == 1 ? 416 : 650;
        s.samples = antialias->isChecked() ? 2 : 1;
        s.maxDepth = depth->value();
        s.shadows = shadows->isChecked();
        s.reflections = reflections->isChecked();
        s.exposure = brightness->value() / 100.;
        return s;
    }
    void markChanged() {
        status->setText("Параметры изменены. Нажмите «Рассчитать».");
        if (rendering) {
            pending = autoRender->isChecked();
            cancel.store(true);
        }
        if (autoRender->isChecked())
            debounce.start();
    }
    void requestRender() {
        debounce.stop();
        if (rendering) {
            pending = true;
            cancel.store(true);
            return;
        }
        if (worker.joinable())
            worker.join();
        rendering = true;
        pending = false;
        cancel.store(false);
        status->setText("Вычисление лучей…");
        auto sceneCopy = scene;
        auto cameraCopy = camera;
        auto options = settings();
        worker = std::thread([this, sceneCopy, cameraCopy, options]() {
            auto started = std::chrono::steady_clock::now();
            QImage image;
            QString error;
            try {
                image =
                    geometry_qt::toImage(geometry::render(sceneCopy, cameraCopy, options, &cancel));
            } catch (const std::exception &e) {
                error = QString::fromUtf8(e.what());
            }
            auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(
                                    std::chrono::steady_clock::now() - started)
                                    .count();
            bool canceled = cancel.load();
            // QImage можно создавать в рабочем потоке; QWidget меняется только в главном.
            QMetaObject::invokeMethod(
                this,
                [this, image = std::move(image), error, milliseconds, canceled]() {
                    if (worker.joinable())
                        worker.join();
                    rendering = false;
                    if (!error.isEmpty())
                        status->setText("Ошибка: " + error);
                    else if (!canceled && !pending && !image.isNull()) {
                        canvas->image = image;
                        canvas->update();
                        ++renderCount;
                        status->setText(QString("%1 × %2 • %3 мс\nСвет: %4; объектов: %5")
                                            .arg(image.width())
                                            .arg(image.height())
                                            .arg(qlonglong(milliseconds))
                                            .arg(qulonglong(scene.lights.size()))
                                            .arg(qulonglong(scene.objects.size())));
                    }
                    if (pending)
                        requestRender();
                },
                Qt::QueuedConnection);
        });
    }
    void waitForRender() {
        QElapsedTimer timeout;
        timeout.start();
        while (rendering || pending || debounce.isActive()) {
            if (timeout.elapsed() > 60000)
                throw std::runtime_error("Render timed out");
            QApplication::processEvents(QEventLoop::AllEvents, 20);
            std::this_thread::sleep_for(std::chrono::milliseconds(1));
        }
        ensure(!canvas->image.isNull(), "render produced an image");
    }
    void smokeTest() {
        quality->setCurrentIndex(0);
        requestRender();
        waitForRender();
        ensure(scene.objects.size() == 3, "three shape types");
        auto baseline = canvas->image.copy();
        brightness->setValue(45);
        waitForRender();
        ensure(canvas->image != baseline, "brightness changes image");
        brightness->setValue(100);
        waitForRender();
        shadows->setChecked(false);
        waitForRender();
        ensure(canvas->image != baseline, "shadow toggle changes image");
        shadows->setChecked(true);
        waitForRender();
        reflections->setChecked(false);
        waitForRender();
        ensure(canvas->image != baseline, "reflection toggle changes image");
        reflections->setChecked(true);
        waitForRender();
        addLight->click();
        waitForRender();
        ensure(scene.lights.size() == 2, "add light");
        lightX->setValue(4.5);
        waitForRender();
        ensure(scene.lights.back().position.x == 4.5, "move selected light");
        double yaw = camera.yaw, pitch = camera.pitch;
        QMouseEvent press(QEvent::MouseButtonPress, QPointF(250, 250), QPointF(250, 250),
                          QPointF(250, 250), Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(canvas, &press);
        QMouseEvent move(QEvent::MouseMove, QPointF(285, 265), QPointF(285, 265), QPointF(285, 265),
                         Qt::NoButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(canvas, &move);
        QMouseEvent release(QEvent::MouseButtonRelease, QPointF(285, 265), QPointF(285, 265),
                            QPointF(285, 265), Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(canvas, &release);
        waitForRender();
        ensure(camera.yaw != yaw && camera.pitch != pitch, "mouse orbit in two axes");
        autoRender->setChecked(false);
        int completed = renderCount;
        brightness->setValue(80);
        QApplication::processEvents();
        ensure(renderCount == completed && !debounce.isActive(), "manual mode waits for button");
        requestRender();
        waitForRender();
        ensure(renderCount > completed, "manual render");
        autoRender->setChecked(true);
        brightness->setValue(70);
        requestRender();
        brightness->setValue(55);
        waitForRender();
        ensure(canvas->image == geometry_qt::toImage(geometry::render(scene, camera, settings())),
               "rapid changes render the newest parameters");
        scene = geometry::demoScene();
        camera = {};
        refreshLights(0);
        brightness->setValue(100);
        quality->setCurrentIndex(1);
        antialias->setChecked(true);
        autoRender->setChecked(true);
        requestRender();
        waitForRender();
    }
};
