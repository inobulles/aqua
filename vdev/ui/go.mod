module aquabsd.black.ui

go 1.24.0

require (
	github.com/inobulles/aqua/external/go-webgpu v0.0.0-20261213194435-64456af77675
	golang.org/x/image v0.34.0
)

require (
	github.com/inobulles/aqua/lib/bindings/go v0.0.0-20261213194435-64456af77675 // indirect
	golang.org/x/text v0.32.0 // indirect
)

replace github.com/inobulles/aqua/external/go-webgpu => ../../external/go-webgpu

replace github.com/inobulles/aqua/lib/bindings/go => ../../lib/bindings/go
