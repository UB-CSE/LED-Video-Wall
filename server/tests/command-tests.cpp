#include <tests-util.hpp>

#include "command.hpp"
#include <format>
#include <fstream>

using namespace nlohmann::json_literals;

#pragma region CommandParser Tests

TEST(CommandParser, Empty) {
  std::string_view input;

  std::optional<std::string> token = CommandParser::NextToken(input);
  ASSERT_THAT(token.has_value(), IsFalse());

  input = "    ";
  token = CommandParser::NextToken(input);
  ASSERT_THAT(token.has_value(), IsFalse());
}

TEST(CommandParser, Basic) {
  std::string_view input = "mycommand arg1 arg2  arg3  ";

  std::optional<std::string> token = CommandParser::NextToken(input);
  ASSERT_THAT(token.has_value(), IsTrue());
  ASSERT_THAT(token.value(), StrEq("mycommand"));
  ASSERT_THAT(input, StrEq("arg1 arg2  arg3  "));

  token = CommandParser::NextToken(input);
  ASSERT_THAT(token.has_value(), IsTrue());
  ASSERT_THAT(token.value(), StrEq("arg1"));
  ASSERT_THAT(input, StrEq("arg2  arg3  "));

  token = CommandParser::NextToken(input);
  ASSERT_THAT(token.has_value(), IsTrue());
  ASSERT_THAT(token.value(), StrEq("arg2"));
  ASSERT_THAT(input, StrEq(" arg3  "));

  token = CommandParser::NextToken(input);
  ASSERT_THAT(token.has_value(), IsTrue());
  ASSERT_THAT(token.value(), StrEq("arg3"));
  ASSERT_THAT(input, StrEq(" "));

  token = CommandParser::NextToken(input);
  ASSERT_THAT(token.has_value(), IsFalse());
}

TEST(CommandParser, SingleQuotes) {
  std::string_view input = "mycommand arg1\t'long \"argument\"' ";

  std::optional<std::string> token = CommandParser::NextToken(input);
  ASSERT_THAT(token.has_value(), IsTrue());
  ASSERT_THAT(token.value(), StrEq("mycommand"));
  ASSERT_THAT(input, StrEq("arg1\t'long \"argument\"' "));

  token = CommandParser::NextToken(input);
  ASSERT_THAT(token.has_value(), IsTrue());
  ASSERT_THAT(token.value(), StrEq("arg1"));
  ASSERT_THAT(input, StrEq("'long \"argument\"' "));

  token = CommandParser::NextToken(input);
  ASSERT_THAT(token.has_value(), IsTrue());
  ASSERT_THAT(token.value(), StrEq("long \"argument\""));
  ASSERT_THAT(input, StrEq(" "));

  token = CommandParser::NextToken(input);
  ASSERT_THAT(token.has_value(), IsFalse());
}

TEST(CommandParser, SingleQuotesEmpty) {
  std::string_view input = "''";

  std::optional<std::string> token = CommandParser::NextToken(input);
  ASSERT_THAT(token.has_value(), IsTrue());
  ASSERT_THAT(token.value(), StrEq(""));
  ASSERT_THAT(input, StrEq(""));

  token = CommandParser::NextToken(input);
  ASSERT_THAT(token.has_value(), IsFalse());
}

TEST(CommandParser, DoubleQuotes) {
  std::string_view input = "mycommand arg1\t\"long 'argument'\" ";

  std::optional<std::string> token = CommandParser::NextToken(input);
  ASSERT_THAT(token.has_value(), IsTrue());
  ASSERT_THAT(token.value(), StrEq("mycommand"));
  ASSERT_THAT(input, StrEq("arg1\t\"long 'argument'\" "));

  token = CommandParser::NextToken(input);
  ASSERT_THAT(token.has_value(), IsTrue());
  ASSERT_THAT(token.value(), StrEq("arg1"));
  ASSERT_THAT(input, StrEq("\"long 'argument'\" "));

  token = CommandParser::NextToken(input);
  ASSERT_THAT(token.has_value(), IsTrue());
  ASSERT_THAT(token.value(), StrEq("long 'argument'"));
  ASSERT_THAT(input, StrEq(" "));

  token = CommandParser::NextToken(input);
  ASSERT_THAT(token.has_value(), IsFalse());
}

TEST(CommandParser, DoubleQuotesEmpty) {
  std::string_view input = "\"\"";

  std::optional<std::string> token = CommandParser::NextToken(input);
  ASSERT_THAT(token.has_value(), IsTrue());
  ASSERT_THAT(token.value(), StrEq(""));
  ASSERT_THAT(input, StrEq(""));

  token = CommandParser::NextToken(input);
  ASSERT_THAT(token.has_value(), IsFalse());
}

TEST(CommandParser, BadQuotes) {
  {
    std::string_view input = "mycommand arg1\t\"long 'argument' ";

    std::optional<std::string> token = CommandParser::NextToken(input);
    ASSERT_THAT(token.has_value(), IsTrue());
    ASSERT_THAT(token.value(), StrEq("mycommand"));
    ASSERT_THAT(input, StrEq("arg1\t\"long 'argument' "));

    token = CommandParser::NextToken(input);
    ASSERT_THAT(token.has_value(), IsTrue());
    ASSERT_THAT(token.value(), StrEq("arg1"));
    ASSERT_THAT(input, StrEq("\"long 'argument' "));

    token = CommandParser::NextToken(input);
    ASSERT_THAT(token.has_value(), IsFalse());
  }

  {
    std::string_view input = "'";

    std::optional<std::string> token = CommandParser::NextToken(input);
    ASSERT_THAT(token.has_value(), IsFalse());
  }
}

TEST(CommandParser, ToArgs) {
  std::string_view input = "mycommand arg1\t\"long 'argument'\" arg3\r\n";
  std::string command;
  std::vector<std::string> args;

  bool result = CommandParser::ToArgs(input, command, args);
  ASSERT_THAT(result, IsTrue());
  ASSERT_THAT(command, StrEq("mycommand"));
  ASSERT_THAT(args, ElementsAre("arg1", "long 'argument'", "arg3"));
}

TEST(CommandParser, Escapes) {
  std::string_view input =
      R"(a\ b "it's a \"test\"" 'don\'t' "back\\slash" "")";

  std::string command;
  std::vector<std::string> args;

  bool result = CommandParser::ToArgs(input, command, args);
  ASSERT_THAT(result, IsTrue());
  ASSERT_THAT(command, StrEq("a b"));
  ASSERT_THAT(args,
              ElementsAre("it's a \"test\"", "don't", "back\\slash", ""));
}

TEST(CommandParser, WebServerEncoding) {
  // Output of LEDVWCommand.String() in the web server for awkward arguments.
  std::string_view input =
      "\"element-create-text\" \"It's a \\\"test\\\"\" \"C:\\\\path\\\\\" \"\" "
      "\"  spaced\ttab \" \"caf\xc3\xa9 \xe2\x9c\x93\" \"\\\\\\\"\"";

  std::string command;
  std::vector<std::string> args;

  bool result = CommandParser::ToArgs(input, command, args);
  ASSERT_THAT(result, IsTrue());
  ASSERT_THAT(command, StrEq("element-create-text"));
  ASSERT_THAT(args, ElementsAre("It's a \"test\"", "C:\\path\\", "",
                                "  spaced\ttab ", "caf\xc3\xa9 \xe2\x9c\x93",
                                "\\\""));
}

TEST(CommandParser, NonAscii) {
  std::string_view input = "mycommand \"caf\xc3\xa9 \xe2\x9c\x93\" x";
  std::string command;
  std::vector<std::string> args;

  bool result = CommandParser::ToArgs(input, command, args);
  ASSERT_THAT(result, IsTrue());
  ASSERT_THAT(args, ElementsAre("caf\xc3\xa9 \xe2\x9c\x93", "x"));
}

TEST(CommandParser, ToArgsMalformed) {
  std::string command;
  std::vector<std::string> args;

  ASSERT_THAT(CommandParser::ToArgs("mycommand \"unclosed", command, args),
              IsFalse());

  args.clear();
  ASSERT_THAT(CommandParser::ToArgs("mycommand trailing\\", command, args),
              IsFalse());

  args.clear();
  ASSERT_THAT(CommandParser::ToArgs("mycommand \"escaped quote\\\"", command,
                                    args),
              IsFalse());
}

TEST(CommandParser, ToArgsNoCommand) {
  std::string_view input = "   ";
  std::string command;
  std::vector<std::string> args;

  bool result = CommandParser::ToArgs(input, command, args);
  ASSERT_THAT(result, IsFalse());
}

#pragma endregion

#pragma region Command Tests

namespace {

class Commands : public Test {
protected:
  MatrixConfig matrixConfig = MakeTestMatrixConfig();
  RTMPServer rtmpServer;
  VirtualCanvas canvas{matrixConfig, rtmpServer,
                       TestResourcesDir / "canvas-configs", false};
  Controller controller{canvas, nullptr, matrixConfig.ns_per_frame};

  nlohmann::json responseJSON;

  static MatrixConfig MakeTestMatrixConfig() {
    MatrixConfig c;
    c.ledvwPort = c.rtmpPort = -1;

    const cv::Size canvasSize(128, 128);

    using namespace std::string_literals;
    auto spec = std::make_shared<LEDMatrixSpec>("spec"s, 2.0F, canvasSize.width,
                                                canvasSize.height);
    auto mat =
        std::make_shared<LEDMatrix>("mat"s, spec,
                                    CanvasPos{
                                        .x = 10,
                                        .y = 10,
                                        .width = static_cast<uint32_t>(canvasSize.width),
                                        .height = static_cast<uint32_t>(canvasSize.height),
                                        .rot = Rotation::DOWN,
                                    });
    MatricesConnection matConn{
        .pin = -1,
        .matrices = {mat},
    };
    auto client =
        std::make_shared<Client>(0xAAAAAAAAAAAA, std::vector{matConn});
    c.clients.push_back(client);
    c.canvas_size = canvasSize;
    c.ns_per_frame = 40000000;
    c.brightness_percent = 100.0;
    c.image_encoding = ImageEncoding::RGB_18;
    return c;
  }

public:
  Commands() {}
  ~Commands() override = default;

  static inline const std::filesystem::path CanvasConfigPath = "input.yaml";
  static inline const std::filesystem::path ExpectedCanvasJSONPath =
      TestResourcesDir / "canvas-configs" / "canvas.json";

  void validateCommonResponseJSON(bool badInvocation = false,
                                  bool noSuchElement = false) {
    ASSERT_THAT(responseJSON, Not(IsEmpty()));

    ASSERT_THAT(responseJSON.contains("bad-invocation"), IsTrue());
    ASSERT_THAT(responseJSON["bad-invocation"].is_boolean(), IsTrue());
    ASSERT_THAT(responseJSON["bad-invocation"].get<bool>(), Eq(badInvocation));

    ASSERT_THAT(responseJSON.contains("no-such-element"), IsTrue());
    ASSERT_THAT(responseJSON["no-such-element"].is_boolean(), IsTrue());
    ASSERT_THAT(responseJSON["no-such-element"].get<bool>(), Eq(noSuchElement));

    const bool expectedSuccess = !badInvocation && !noSuchElement;

    ASSERT_THAT(responseJSON.contains("success"), IsTrue());
    ASSERT_THAT(responseJSON["success"].is_boolean(), IsTrue());
    ASSERT_THAT(responseJSON["success"].get<bool>(), Eq(expectedSuccess));
  }

  void doCommand(const std::string &line, bool *isPausedPtr = nullptr,
                 bool *isRunningPtr = nullptr) {
    bool isPaused = isPausedPtr ? *isPausedPtr : false;
    bool isRunning = isRunningPtr ? *isRunningPtr : true;

    responseJSON = ProcessCommand(canvas, controller, line, isPaused, isRunning,
                                  spdlog::default_logger());

    if (isPausedPtr) {
      *isPausedPtr = isPaused;
    } else {
      ASSERT_THAT(isPaused, IsFalse());
    }

    if (isRunningPtr) {
      *isRunningPtr = isRunning;
    } else {
      ASSERT_THAT(isPaused, IsFalse());
    }
  }
};

} // namespace

TEST_F(Commands, CanvasGetRegion) {
  doCommand("canvas-get-region");
  validateCommonResponseJSON();

  ASSERT_THAT(responseJSON.contains("matrices"), IsTrue());
  const nlohmann::json matricesJSON = responseJSON["matrices"];

  ASSERT_THAT(matricesJSON.is_array(), IsTrue());
  ASSERT_THAT(matricesJSON.size(), Eq(1));
  nlohmann::json matJSON = matricesJSON.at(0);

  ASSERT_THAT(matJSON.contains("size"), IsTrue());
  ASSERT_THAT(matJSON.at("size").is_object(), IsTrue());

  nlohmann::json sizeJSON = matJSON["size"];
  ASSERT_THAT(sizeJSON.contains("width"), IsTrue());
  ASSERT_THAT(sizeJSON.at("width").is_number_integer(), IsTrue());
  ASSERT_THAT(sizeJSON.at("width").get<uint32_t>(), Eq(128));

  ASSERT_THAT(sizeJSON.contains("height"), IsTrue());
  ASSERT_THAT(sizeJSON.at("height").is_number_integer(), IsTrue());
  ASSERT_THAT(sizeJSON.at("height").get<uint32_t>(), Eq(128));

  ASSERT_THAT(matJSON.contains("location"), IsTrue());
  ASSERT_THAT(matJSON.at("location").is_object(), IsTrue());

  nlohmann::json locJSON = matJSON["location"];
  ASSERT_THAT(locJSON.contains("x"), IsTrue());
  ASSERT_THAT(locJSON.at("x").is_number_integer(), IsTrue());
  ASSERT_THAT(locJSON.at("x").get<uint32_t>(), Eq(10));

  ASSERT_THAT(locJSON.contains("y"), IsTrue());
  ASSERT_THAT(locJSON.at("y").is_number_integer(), IsTrue());
  ASSERT_THAT(locJSON.at("y").get<uint32_t>(), Eq(10));
}

TEST_F(Commands, CanvasLoad) {
  const std::string commandLine =
      std::format(R"(canvas-load "{}")", CanvasConfigPath.string());

  doCommand(commandLine);
  validateCommonResponseJSON();

  ASSERT_THAT(canvas.getElementCount(), Eq(3));
  // See the test "Canvas.LoadAndSave" for full load testing.
}

TEST_F(Commands, CanvasSave) {
  ASSERT_THAT(canvas.loadElementConfig(CanvasConfigPath), IsTrue());

  const std::filesystem::path saveFilePath =
      getTestOutputDirPath() / "input.yaml";
  ASSERT_THAT(std::filesystem::exists(saveFilePath), IsFalse());

  const std::string commandLine =
      std::format(R"(canvas-save "{}")", saveFilePath.string());

  doCommand(commandLine);
  validateCommonResponseJSON();

  ASSERT_THAT(std::filesystem::exists(saveFilePath), IsTrue());

  // YAML::Node equality does not work so just compare the file contents
  ASSERT_THAT(
      readFile(saveFilePath),
      StrEq(readFile(TestResourcesDir / "canvas-configs" / CanvasConfigPath)));
}

TEST_F(Commands, CanvasClear) {
  ASSERT_THAT(canvas.loadElementConfig(CanvasConfigPath), IsTrue());
  ASSERT_THAT(canvas.getElementCount(), Eq(3));

  doCommand("canvas-clear");
  validateCommonResponseJSON();

  ASSERT_THAT(canvas.getElementCount(), Eq(0));
}

TEST_F(Commands, CanvasGetElements) {
  ASSERT_THAT(canvas.loadElementConfig(CanvasConfigPath), IsTrue());

  doCommand("canvas-get-elements");
  validateCommonResponseJSON();

  ASSERT_THAT(responseJSON.contains("canvas"), IsTrue());
  const nlohmann::json elementsJSON = responseJSON["canvas"];

  {
    const std::filesystem::path savePath =
        getTestOutputDirPath() / "canvas.json";
    std::ofstream ofs(savePath);
    ASSERT_THAT(ofs.good(), IsTrue());

    ofs << elementsJSON.dump(2);
  }

  nlohmann::json expectedElementsJSON;
  {
    std::ifstream ifs(ExpectedCanvasJSONPath);
    ASSERT_THAT(ifs.good(), IsTrue());
    expectedElementsJSON = nlohmann::json::parse(ifs, nullptr, true, true);
  }

  ASSERT_THAT(elementsJSON, Eq(expectedElementsJSON));
}

TEST_F(Commands, CanvasGetElementsConfigName) {
  // No config loaded.
  doCommand("canvas-get-elements");
  validateCommonResponseJSON();
  ASSERT_THAT(responseJSON.contains("config-name"), IsTrue());
  ASSERT_THAT(responseJSON["config-name"].is_null(), IsTrue());

  // Loaded config.
  doCommand(std::format(R"(canvas-load "{}")", CanvasConfigPath.string()));
  validateCommonResponseJSON();
  doCommand("canvas-get-elements");
  ASSERT_THAT(responseJSON["config-name"], Eq(CanvasConfigPath.string()));

  // Saving under a new name makes it the current config.
  const std::filesystem::path savePath =
      getTestOutputDirPath() / "config-name.yaml";
  doCommand(std::format(R"(canvas-save "{}")", savePath.string()));
  validateCommonResponseJSON();
  doCommand("canvas-get-elements");
  ASSERT_THAT(responseJSON["config-name"], Eq(savePath.string()));

  // Clearing forgets it.
  doCommand("canvas-clear");
  doCommand("canvas-get-elements");
  ASSERT_THAT(responseJSON["config-name"].is_null(), IsTrue());

  // A failed load leaves no config name.
  doCommand(std::format(R"(canvas-load "{}")", savePath.string()));
  doCommand(R"(canvas-load "does-not-exist.yaml")");
  doCommand("canvas-get-elements");
  ASSERT_THAT(responseJSON["config-name"].is_null(), IsTrue());
}

TEST_F(Commands, ElementRename) {
  auto elem = std::make_shared<ImageElement>("parrot", ParrotTestImagePath);
  elem->setName("Cool Parrot");

  canvas.addElement(elem);

  const std::string newName = "Awesome Parrot";

  const std::string commandLine =
      std::format(R"(element-rename parrot "{}")", newName);

  doCommand(commandLine);
  validateCommonResponseJSON();

  ASSERT_THAT(elem->getName(), StrEq(newName));
}

TEST_F(Commands, ElementMove) {
  auto elem = std::make_shared<ImageElement>("parrot", ParrotTestImagePath);
  elem->setLocation(cv::Point(10, 15));

  canvas.addElement(elem);

  cv::Point newLocation(25, 30);

  const std::string commandLine =
      std::format("element-move parrot {} {}", newLocation.x, newLocation.y);

  doCommand(commandLine);
  validateCommonResponseJSON();

  ASSERT_THAT(elem->getLocation().x, Eq(newLocation.x));
  ASSERT_THAT(elem->getLocation().y, Eq(newLocation.y));
}

TEST_F(Commands, ElementRotate) {
  auto elem = std::make_shared<ImageElement>("parrot", ParrotTestImagePath);
  elem->setRotation(15);

  canvas.addElement(elem);

  double newRotation = 25.7;

  const std::string commandLine =
      std::format("element-rotate parrot {}", newRotation);

  doCommand(commandLine);
  validateCommonResponseJSON();

  ASSERT_THAT(elem->getRotation(), DoubleEq(newRotation));
}

TEST_F(Commands, ElementResize) {
  auto elem = std::make_shared<ImageElement>("parrot", ParrotTestImagePath);
  elem->setLocation(cv::Point(10, 15));

  canvas.addElement(elem);

  doCommand("element-resize parrot 32 40");
  validateCommonResponseJSON();

  ASSERT_THAT(elem->getSize().width, Eq(32));
  ASSERT_THAT(elem->getSize().height, Eq(40));
  // Location is unchanged when not specified
  ASSERT_THAT(elem->getRawLocation().x, Eq(10));
  ASSERT_THAT(elem->getRawLocation().y, Eq(15));
}

TEST_F(Commands, ElementResizeWithLocation) {
  auto elem = std::make_shared<ImageElement>("parrot", ParrotTestImagePath);
  elem->setLocation(cv::Point(10, 15));

  canvas.addElement(elem);

  doCommand("element-resize parrot 32 40 -5 7");
  validateCommonResponseJSON();

  ASSERT_THAT(elem->getSize().width, Eq(32));
  ASSERT_THAT(elem->getSize().height, Eq(40));
  ASSERT_THAT(elem->getRawLocation().x, Eq(-5));
  ASSERT_THAT(elem->getRawLocation().y, Eq(7));
}

TEST_F(Commands, ElementMoveUp) {
  auto elem1 = std::make_shared<ImageElement>("parrot", ParrotTestImagePath);
  auto elem2 =
      std::make_shared<ImageElement>("butterfly", ButterflyTestImagePath);

  canvas.addElement(elem1);
  canvas.addElement(elem2);

  ASSERT_THAT(canvas.getElements(), ElementsAre(elem2, elem1));

  const std::string commandLine = std::format("element-move-up parrot");

  doCommand(commandLine);
  validateCommonResponseJSON();

  ASSERT_THAT(canvas.getElements(), ElementsAre(elem1, elem2));
}

TEST_F(Commands, ElementMoveDown) {
  auto elem1 = std::make_shared<ImageElement>("parrot", ParrotTestImagePath);
  auto elem2 =
      std::make_shared<ImageElement>("butterfly", ButterflyTestImagePath);

  canvas.addElement(elem1);
  canvas.addElement(elem2);

  ASSERT_THAT(canvas.getElements(), ElementsAre(elem2, elem1));

  const std::string commandLine = std::format("element-move-down butterfly");

  doCommand(commandLine);
  validateCommonResponseJSON();

  ASSERT_THAT(canvas.getElements(), ElementsAre(elem1, elem2));
}

TEST_F(Commands, ElementDelete) {
  auto elem1 = std::make_shared<ImageElement>("parrot", ParrotTestImagePath);
  auto elem2 =
      std::make_shared<ImageElement>("butterfly", ButterflyTestImagePath);

  canvas.addElement(elem1);
  canvas.addElement(elem2);

  ASSERT_THAT(canvas.getElements(), ElementsAre(elem2, elem1));

  const std::string commandLine = std::format("element-delete butterfly");

  doCommand(commandLine);
  validateCommonResponseJSON();

  ASSERT_THAT(canvas.getElements(), ElementsAre(elem1));
}

TEST_F(Commands, ElementSetPreserveAspectRatio) {
  auto elem = std::make_shared<ImageElement>("parrot", ParrotTestImagePath);
  ASSERT_THAT(elem->getPreserveAspectRatio(), IsTrue());

  canvas.addElement(elem);

  const std::string commandLine =
      std::format("element-set-preserve-aspect-ratio parrot false");

  doCommand(commandLine);
  validateCommonResponseJSON();

  ASSERT_THAT(elem->getPreserveAspectRatio(), IsFalse());
}

TEST_F(Commands, ImageNew) {
  const std::string commandLine =
      std::format(R"(image-new "{}")", ButterflyTestImagePath.string());

  doCommand(commandLine);
  validateCommonResponseJSON();

  ASSERT_THAT(responseJSON.contains("id"), IsTrue());
  ASSERT_THAT(responseJSON["id"].is_string(), IsTrue());
  const auto uid = responseJSON["id"].get<std::string>();

  auto element =
      std::dynamic_pointer_cast<ImageElement>(canvas.getElement(uid));
  ASSERT_THAT(element, NotNull());

  ASSERT_THAT(element->getImageFilePath(), StrEq(ButterflyTestImagePath));
}

TEST_F(Commands, ImageSetFile) {
  auto elem = std::make_shared<ImageElement>("parrot", ParrotTestImagePath);
  canvas.addElement(elem);

  const std::string commandLine = std::format(R"(image-set-file parrot "{}")",
                                              ButterflyTestImagePath.string());

  doCommand(commandLine);
  validateCommonResponseJSON();

  ASSERT_THAT(elem->getImageFilePath(), StrEq(ButterflyTestImagePath.string()));
}

TEST_F(Commands, CarouselNew) {
  const std::vector filepaths = {
      ParrotTestImagePath.string(),
      ButterflyTestImagePath.string(),
  };

  const std::string commandLine =
      std::format(R"(carousel-new 3 "{}" "{}")", filepaths[0], filepaths[1]);

  doCommand(commandLine);
  validateCommonResponseJSON();

  ASSERT_THAT(responseJSON.contains("id"), IsTrue());
  ASSERT_THAT(responseJSON["id"].is_string(), IsTrue());
  const auto uid = responseJSON["id"].get<std::string>();

  auto element =
      std::dynamic_pointer_cast<CarouselElement>(canvas.getElement(uid));
  ASSERT_THAT(element, NotNull());

  ASSERT_THAT(element->getImageFilePaths(), ElementsAreArray(filepaths));
  ASSERT_THAT(element->getFrameRate(), Eq(3));
}

TEST_F(Commands, CarouselSetFiles) {
  const std::vector originalFilepaths = {
      ParrotTestImagePath.string(),
      ButterflyTestImagePath.string(),
  };
  auto elem =
      std::make_shared<CarouselElement>("carousel", originalFilepaths, 1);
  canvas.addElement(elem);

  const std::vector newFilePaths = {
      ButterflyTestImagePath.string(),
      RainbowTestImagePath.string(),
  };

  const std::string commandLine =
      std::format(R"(carousel-set-files carousel "{}" "{}")", newFilePaths[0],
                  newFilePaths[1]);

  doCommand(commandLine);
  validateCommonResponseJSON();

  ASSERT_THAT(elem->getImageFilePaths(), ElementsAreArray(newFilePaths));
}

TEST_F(Commands, CarouselSetFrameRate) {
  const std::vector filePaths = {
      ParrotTestImagePath.string(),
      ButterflyTestImagePath.string(),
  };
  auto elem = std::make_shared<CarouselElement>("carousel", filePaths, 1);
  canvas.addElement(elem);

  constexpr int newFrameRate = 2;

  const std::string commandLine =
      std::format("carousel-set-framerate carousel {}", newFrameRate);

  doCommand(commandLine);
  validateCommonResponseJSON();

  ASSERT_THAT(elem->getFrameRate(), Eq(newFrameRate));
}

TEST_F(Commands, VideoSetFile) {
  auto elem = std::make_shared<VideoElement>("alan", AlanTestVideoPath, 30);
  canvas.addElement(elem);

  const std::string commandLine =
      std::format(R"(video-set-file alan "{}")", ConwayTestVideoPath.string());

  doCommand(commandLine);
  validateCommonResponseJSON();

  ASSERT_THAT(elem->getVideoFilePath(), StrEq(ConwayTestVideoPath.string()));
}

TEST_F(Commands, VideoNew) {
  const std::string commandLine =
      std::format(R"(video-new "{}" 30)", AlanTestVideoPath.string());

  doCommand(commandLine);
  validateCommonResponseJSON();

  ASSERT_THAT(responseJSON.contains("id"), IsTrue());
  ASSERT_THAT(responseJSON["id"].is_string(), IsTrue());
  const auto uid = responseJSON["id"].get<std::string>();

  auto element =
      std::dynamic_pointer_cast<VideoElement>(canvas.getElement(uid));
  ASSERT_THAT(element, NotNull());

  ASSERT_THAT(element->getVideoFilePath(), StrEq(AlanTestVideoPath.string()));
  ASSERT_THAT(element->getFrameRate(), Eq(30));

  // New videos get an initial size, so clients can display them.
  ASSERT_THAT(element->getSize().empty(), IsFalse());
  ASSERT_THAT(responseJSON["element"]["size"]["width"].get<int>(),
              Eq(element->getSize().width));
  ASSERT_THAT(responseJSON["element"]["size"]["height"].get<int>(),
              Eq(element->getSize().height));
}

TEST_F(Commands, VideoSetFrameRate) {
  auto elem = std::make_shared<VideoElement>("alan", AlanTestVideoPath, 30);
  canvas.addElement(elem);

  constexpr int newFrameRate = 20;

  const std::string commandLine =
      std::format("video-set-framerate alan {}", newFrameRate);

  doCommand(commandLine);
  validateCommonResponseJSON();

  ASSERT_THAT(elem->getFrameRate(), Eq(newFrameRate));
}

TEST_F(Commands, RTMPNew) {
  const std::string streamName = "My Stream";

  const std::string commandLine =
      std::format(R"(rtmp-new "{}" 30)", streamName);

  doCommand(commandLine);
  validateCommonResponseJSON();

  ASSERT_THAT(responseJSON.contains("id"), IsTrue());
  ASSERT_THAT(responseJSON["id"].is_string(), IsTrue());
  const auto uid = responseJSON["id"].get<std::string>();

  auto element =
      std::dynamic_pointer_cast<RTMPStreamElement>(canvas.getElement(uid));
  ASSERT_THAT(element, NotNull());

  ASSERT_THAT(element->getStreamName(), StrEq(streamName));
  ASSERT_THAT(element->getFrameRate(), Eq(30));

  // New streams get an initial size, so clients can display them.
  ASSERT_THAT(element->getSize().empty(), IsFalse());
  ASSERT_THAT(responseJSON["element"]["size"]["width"].get<int>(),
              Eq(element->getSize().width));
  ASSERT_THAT(responseJSON["element"]["size"]["height"].get<int>(),
              Eq(element->getSize().height));
}

TEST_F(Commands, RTMPSetStreamName) {
  auto elem =
      std::make_shared<RTMPStreamElement>("rtmp", rtmpServer, "mystream", 30);
  canvas.addElement(elem);

  const std::string newStreamName = "New Stream";

  const std::string commandLine =
      std::format(R"(rtmp-set-stream-name rtmp "{}")", newStreamName);

  doCommand(commandLine);
  validateCommonResponseJSON();

  ASSERT_THAT(elem->getStreamName(), StrEq(newStreamName));
}

TEST_F(Commands, RTMPSetFrameRate) {
  auto elem =
      std::make_shared<RTMPStreamElement>("rtmp", rtmpServer, "mystream", 30);
  canvas.addElement(elem);

  constexpr int newFrameRate = 20;

  const std::string commandLine =
      std::format("rtmp-set-framerate rtmp {}", newFrameRate);

  doCommand(commandLine);
  validateCommonResponseJSON();

  ASSERT_THAT(elem->getFrameRate(), Eq(newFrameRate));
}

// Unfortunately we cannot initialize CEF for unit tests so no web browser
// command tests.

TEST_F(Commands, TextNew) {
  const std::string content = "My Text";

  const std::string commandLine = std::format(
      R"(text-new "{}" "{}" 24 255 128 200)", content, RobotoFontPath.string());

  doCommand(commandLine);
  validateCommonResponseJSON();

  ASSERT_THAT(responseJSON.contains("id"), IsTrue());
  ASSERT_THAT(responseJSON["id"].is_string(), IsTrue());
  const auto uid = responseJSON["id"].get<std::string>();

  auto element = std::dynamic_pointer_cast<TextElement>(canvas.getElement(uid));
  ASSERT_THAT(element, NotNull());

  ASSERT_THAT(element->getText(), StrEq(content));
  ASSERT_THAT(element->getFontPath(), StrEq(RobotoFontPath.string()));
  ASSERT_THAT(element->getFontSize(), Eq(24));
  ASSERT_THAT(element->getColor()[0], Eq(200)); // B
  ASSERT_THAT(element->getColor()[1], Eq(128)); // G
  ASSERT_THAT(element->getColor()[2], Eq(255)); // R
}

TEST_F(Commands, TextSetContent) {
  auto elem = std::make_shared<TextElement>("elem", "Hello!", RobotoFontPath,
                                            24, cv::Scalar(0, 0, 255));
  canvas.addElement(elem);

  const std::string newContent = "Does this work??";

  const std::string commandLine =
      std::format(R"(text-set-content elem "{}")", newContent);

  doCommand(commandLine);
  validateCommonResponseJSON();

  ASSERT_THAT(elem->getText(), StrEq(newContent));
}

TEST_F(Commands, TextSetFont) {
  auto elem = std::make_shared<TextElement>("elem", "Hello!", RobotoFontPath,
                                            24, cv::Scalar(0, 0, 255));
  canvas.addElement(elem);

  const std::string commandLine =
      std::format(R"(text-set-font elem "{}")", LobsterFontPath.string());

  doCommand(commandLine);
  validateCommonResponseJSON();

  ASSERT_THAT(elem->getFontPath(), StrEq(LobsterFontPath.string()));
}

TEST_F(Commands, TextSetFontSize) {
  auto elem = std::make_shared<TextElement>("elem", "Hello!", RobotoFontPath,
                                            24, cv::Scalar(0, 0, 255));
  canvas.addElement(elem);

  doCommand("text-set-font-size elem 30");
  validateCommonResponseJSON();

  ASSERT_THAT(elem->getFontSize(), Eq(30));
}

TEST_F(Commands, TextSetColor) {
  auto elem = std::make_shared<TextElement>("elem", "Hello!", RobotoFontPath,
                                            24, cv::Scalar(0, 0, 255));
  canvas.addElement(elem);

  const std::string commandLine =
      std::format("text-set-color elem 100 200 50"); // R, G, B

  doCommand(commandLine);
  validateCommonResponseJSON();

  ASSERT_THAT(elem->getColor()[0], Eq(50));  // B
  ASSERT_THAT(elem->getColor()[1], Eq(200)); // G
  ASSERT_THAT(elem->getColor()[2], Eq(100)); // R
}

#pragma endregion
