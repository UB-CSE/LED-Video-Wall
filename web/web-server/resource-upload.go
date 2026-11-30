package main

import (
	"crypto/sha256"
	"encoding/hex"
	"errors"
	"fmt"
	"io"
	"io/fs"
	"net/http"
	"os"
	"path/filepath"
	"strings"

	"github.com/gin-gonic/gin"
)

type resourceUploadKind struct {
	name string
	maxSize int64
	uploadExtensions map[string]string
	canonicalExtensions map[string]string
	listExtensions []string
	formatsDescription string
}

var imageUpload = resourceUploadKind{
	name:    "image",
	maxSize: 10 << 20, // 10 MB
	uploadExtensions: map[string]string{
		".png":  "image/png",
		".jpg":  "image/jpeg",
		".jpeg": "image/jpeg",
	},
	canonicalExtensions: map[string]string{
		"image/png":  ".png",
		"image/jpeg": ".jpg",
	},
	listExtensions:     []string{".png", ".jpg", ".jpeg"},
	formatsDescription: "PNG and JPEG images",
}

var videoUpload = resourceUploadKind{
	name:    "video",
	maxSize: 200 << 20, // 200 MB
	uploadExtensions: map[string]string{
		".mp4":  "video/mp4",
		".m4v":  "video/mp4",
		".webm": "video/webm",
	},
	canonicalExtensions: map[string]string{
		"video/mp4":  ".mp4",
		"video/webm": ".webm",
	},
	listExtensions:     []string{".mp4", ".m4v", ".webm", ".mov", ".mkv", ".avi"},
	formatsDescription: "MP4 and WebM videos",
}

func handleResourceUpload(c *gin.Context, serverConfig *ServerConfig, kind resourceUploadKind) {
	c.Request.Body = http.MaxBytesReader(
		c.Writer,
		c.Request.Body,
		kind.maxSize+(1<<20),
	)

	fileHeader, err := c.FormFile("file")
	if err != nil {
		var maxBytesErr *http.MaxBytesError
		if errors.As(err, &maxBytesErr) {
			c.JSON(http.StatusRequestEntityTooLarge, gin.H{
				"error": fmt.Sprintf("File exceeds the %d MB upload limit", kind.maxSize>>20),
			})
			return
		}
		c.JSON(http.StatusBadRequest, gin.H{
			"error": "Missing or invalid file upload",
		})
		return
	}

	if fileHeader.Size == 0 {
		c.JSON(http.StatusBadRequest, gin.H{"error": "Empty file"})
		return
	}

	if fileHeader.Size > kind.maxSize {
		c.JSON(http.StatusRequestEntityTooLarge, gin.H{
			"error": fmt.Sprintf("File exceeds the %d MB upload limit", kind.maxSize>>20),
		})
		return
	}

	ext := strings.ToLower(filepath.Ext(fileHeader.Filename))
	expectedContentType, ok := kind.uploadExtensions[ext]
	if !ok {
		c.JSON(http.StatusBadRequest, gin.H{
			"error": fmt.Sprintf("Only %s are supported", kind.formatsDescription),
		})
		return
	}

	src, err := fileHeader.Open()
	if err != nil {
		c.JSON(http.StatusInternalServerError, gin.H{
			"error": "Failed to read uploaded file",
		})
		return
	}
	defer src.Close()

	// Verify that the file contents match the extension.
	header := make([]byte, 512)
	n, err := io.ReadFull(src, header)
	if err != nil && err != io.EOF && err != io.ErrUnexpectedEOF {
		c.JSON(http.StatusBadRequest, gin.H{"error": "Invalid " + kind.name})
		return
	}

	contentType := http.DetectContentType(header[:n])
	if contentType != expectedContentType {
		c.JSON(http.StatusBadRequest, gin.H{
			"error": fmt.Sprintf("File contents do not match the %s extension", kind.name),
		})
		return
	}

	// Rewind the uploaded file.
	if _, err := src.Seek(0, io.SeekStart); err != nil {
		c.JSON(http.StatusInternalServerError, gin.H{
			"error": "Failed to read uploaded file",
		})
		return
	}

	// Ensure the upload directory exists.
	if err = os.MkdirAll(serverConfig.UserResourceUploadsDir, 0755); err != nil {
		c.JSON(http.StatusInternalServerError, gin.H{
			"error": "Failed to create upload directory",
		})
		return
	}

	saveError := "Failed to save " + kind.name

	tmp, err := os.CreateTemp(serverConfig.UserResourceUploadsDir, ".upload-*.tmp")
	if err != nil {
		c.JSON(http.StatusInternalServerError, gin.H{"error": saveError})
		return
	}
	tmpPath := tmp.Name()
	defer func() { _ = os.Remove(tmpPath) }()

	hasher := sha256.New()
	written, copyErr := io.Copy(io.MultiWriter(tmp, hasher), io.LimitReader(src, kind.maxSize+1))
	closeErr := tmp.Close()

	if copyErr != nil || closeErr != nil || written > kind.maxSize {
		c.JSON(http.StatusInternalServerError, gin.H{"error": saveError})
		return
	}

	filename := hex.EncodeToString(hasher.Sum(nil)) + kind.canonicalExtensions[contentType]
	dstPath := filepath.Join(serverConfig.UserResourceUploadsDir, filename)

	if err := os.Link(tmpPath, dstPath); err != nil {
		if errors.Is(err, fs.ErrExist) {
			c.JSON(http.StatusOK, gin.H{
				"filename":  filename,
				"duplicate": true,
			})
			return
		}

		c.JSON(http.StatusInternalServerError, gin.H{"error": saveError})
		return
	}

	c.JSON(http.StatusCreated, gin.H{
		"filename":  filename,
		"duplicate": false,
	})
}
