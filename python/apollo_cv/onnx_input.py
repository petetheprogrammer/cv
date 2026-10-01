"""Optional CUDA image-to-tensor input for a synchronous ONNX detector.

Resize/padding use OpenCV unchanged. A small uint8 image is uploaded instead
of a float32 tensor four times its size. One explicit stream orders the upload,
RGB conversion and inference. No reduced precision or model conversion.
"""
import numpy as np

_SOURCE = r'''
extern "C" __global__ void image_tensor(const unsigned char* pixels, float* out, int n) {
    int i = blockDim.x * blockIdx.x + threadIdx.x;
    if (i < n * 3) {
        int channel = i / n, pixel = i % n;
        out[i] = __fdiv_rn((float)pixels[pixel * 3 + 2 - channel], 255.0f);
    }
}
'''


class CudaImageInput:
    """Single-owner buffers; outputs are valid until the next synchronous run."""
    def __init__(self, size):
        import cupy as cp
        self.cp, self.size = cp, size
        self.device = cp.cuda.Device(0)
        with self.device:
            self.stream = cp.cuda.Stream(non_blocking=True)
            self.memory = cp.cuda.alloc_pinned_memory(size*size*3)
            self.canvas = np.frombuffer(self.memory, np.uint8, count=size*size*3).reshape(size,size,3)
            self.pixels = cp.empty((size,size,3),cp.uint8)
            self.tensor = cp.empty((1,3,size,size),cp.float32)
            self.kernel = cp.RawKernel(_SOURCE, 'image_tensor')
            self.kernel.compile()
        self.binding = None

    @property
    def provider_options(self):
        return {'device_id': 0, 'user_compute_stream': str(self.stream.ptr), 'do_copy_in_default_stream': '1'}

    def bind(self, session):
        self.binding = session.io_binding()
        self.binding.bind_input(session.get_inputs()[0].name, 'cuda', 0, np.float32,
                                self.tensor.shape, self.tensor.data.ptr)
        self.binding.bind_output(session.get_outputs()[0].name, 'cpu')

    def upload(self):
        # Caller enters the same stream used by the ONNX CUDA provider.
        self.pixels.set(self.canvas, stream=self.stream)
        count=self.size*self.size
        self.kernel(((count*3+255)//256,), (256,), (self.pixels,self.tensor,np.int32(count)))

    def run(self, session):
        with self.device, self.stream:
            self.upload()
            session.run_with_iobinding(self.binding)
            # Keep explicit synchronization: handing incomplete results to a
            # controller predictor would defeat the frame freshness checks.
            self.stream.synchronize()
            return self.binding.get_outputs()[0].numpy()
