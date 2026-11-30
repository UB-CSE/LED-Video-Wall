package main

import (
	"encoding/json"
	"errors"
	"log"
	"net/http"
	"os"
	"path/filepath"
	"strings"
	"time"

	"github.com/gin-gonic/gin"
	"github.com/gorilla/websocket"
)

var upgrader = websocket.Upgrader{}

const (
	wsWriteWait  = 10 * time.Second
	wsPongWait   = 20 * time.Second
	wsPingPeriod = (wsPongWait * 9) / 10
)

func startWebsocketKeepalive(wsConn *websocket.Conn) func() {
	_ = wsConn.SetReadDeadline(time.Now().Add(wsPongWait))
	wsConn.SetPongHandler(func(string) error {
		return wsConn.SetReadDeadline(time.Now().Add(wsPongWait))
	})

	done := make(chan struct{})
	go func() {
		ticker := time.NewTicker(wsPingPeriod)
		defer ticker.Stop()
		for {
			select {
			case <-done:
				return
			case <-ticker.C:
				err := wsConn.WriteControl(websocket.PingMessage, nil, time.Now().Add(wsWriteWait))
				if err != nil {
					log.Println("ping:", err)
					_ = wsConn.Close()
					return
				}
			}
		}
	}()

	return func() { close(done) }
}

var vwServerManager = NewLEDVWServerManager()

func getFileNames(dir string, extensions []string) []string {
	entries, err := os.ReadDir(dir)
	if err != nil {
		log.Fatal(err)
	}

	var names []string
	for _, entry := range entries {
		ext := filepath.Ext(entry.Name())
		if entry.IsDir() {
			continue
		}
		for e := range extensions {
			if strings.EqualFold(extensions[e], ext) {
				names = append(names, entry.Name())
				break
			}
		}
	}

	return names
}

func setupRouter(serverConfig *ServerConfig) *gin.Engine {
	r := gin.Default()

	r.GET("/ping", func(c *gin.Context) {
		c.String(http.StatusOK, "pong")
	})

	r.GET("/api/list-video-walls", func(c *gin.Context) {
		entries, err := os.ReadDir(serverConfig.MatrixConfigsDir)
		if err != nil {
			log.Fatal(err)
		}

		var names []string
		for _, entry := range entries {
			if !entry.IsDir() && strings.EqualFold(filepath.Ext(entry.Name()), ".yaml") {
				name := strings.TrimSuffix(entry.Name(), filepath.Ext(entry.Name()))
				names = append(names, name)
			}
		}

		c.JSON(http.StatusOK, names)
	})

	r.GET("/api/resources/:resource", func(ctx *gin.Context) {
		resourceName := ctx.Params.ByName("resource")
		ctx.File(filepath.Join(serverConfig.UserResourceUploadsDir, resourceName))
	})

	r.GET("/api/font/:font", func(ctx *gin.Context) {
		fontName := ctx.Params.ByName("font")
		ctx.File(filepath.Join(serverConfig.FontsDir, fontName))
	})

	r.GET("/api/list-fonts", func(c *gin.Context) {
		names := getFileNames(serverConfig.FontsDir, []string{".ttf"})
		c.JSON(http.StatusOK, names)
	})

	r.GET("/api/list-images", func(c *gin.Context) {
		names := getFileNames(serverConfig.UserResourceUploadsDir, imageUpload.listExtensions)
		c.JSON(http.StatusOK, names)
	})

	r.GET("/api/list-videos", func(c *gin.Context) {
		names := getFileNames(serverConfig.UserResourceUploadsDir, videoUpload.listExtensions)
		c.JSON(http.StatusOK, names)
	})

	r.POST("/api/upload-image", func(c *gin.Context) {
		handleResourceUpload(c, serverConfig, imageUpload)
	})

	r.POST("/api/upload-video", func(c *gin.Context) {
		handleResourceUpload(c, serverConfig, videoUpload)
	})

	r.GET("/api/list-config-files", func(c *gin.Context) {
		entries, err := os.ReadDir(serverConfig.UserCanvasConfigsDir)
		if err != nil {
			log.Fatal(err)
		}

		var names []string
		for _, entry := range entries {
			if !entry.IsDir() && strings.EqualFold(filepath.Ext(entry.Name()), ".yaml") {
				names = append(names, entry.Name())
			}
		}

		c.JSON(http.StatusOK, names)
	})

	r.GET("/api/video-wall/:name", func(ctx *gin.Context) {
		wallName := ctx.Params.ByName("name")

		_, ok := GetMatrixConfigFile(wallName, serverConfig)
		if !ok {
			ctx.AbortWithStatus(http.StatusNotFound)
			return
		}

		wsConn, err := upgrader.Upgrade(ctx.Writer, ctx.Request, nil)
		if err != nil {
			log.Println("upgrade:", err)
			return
		}

		defer func() { _ = wsConn.Close() }()

		ok = vwServerManager.StartServer(wallName, serverConfig)
		if !ok {
			log.Println("failed to start server for wall", wallName)
			return
		}

		stopKeepalive := startWebsocketKeepalive(wsConn)
		defer stopKeepalive()

		for {
			command := &LEDVWCommand{}
			err := wsConn.ReadJSON(command)
			if err != nil {
				log.Println("read:", err)
				break
			}

			response, err := vwServerManager.RunCommand(command, wallName)
			serverStopped := errors.Is(err, ErrServerNotRunning)
			if err != nil {
				log.Printf("failed to run command %q on wall %s: %v", command.Name, wallName, err)

				// Still send exactly one response per command so the client doesn't
				// mismatch later responses.
				errorResponse, _ := json.Marshal(map[string]any{
					"success": false,
					"error":   err.Error(),
				})
				response = string(errorResponse)
			}

			// Pongs aren't processed while blocked on a command, so give the client a
			// fresh window once the command completes.
			_ = wsConn.SetReadDeadline(time.Now().Add(wsPongWait))

			err = wsConn.WriteMessage(websocket.TextMessage, []byte(response))
			if err != nil {
				log.Println("write:", err)
				break
			}

			if serverStopped {
				break
			}
		}
	})

	return r
}

func main() {
	log.SetPrefix("[LEDVW-Web-Server] ")

	serverConfig := GetServerConfig()
	if serverConfig.DebugMode {
		gin.SetMode(gin.DebugMode)
	} else {
		gin.SetMode(gin.ReleaseMode)
	}

	r := setupRouter(serverConfig)

	_ = r.Run(":5000")
}
