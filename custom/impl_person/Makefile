CUDA_VER:=12.2
SRCS:= $(wildcard *.cpp)
OBJS:= $(SRCS:.cpp=.o)
CUOBJS:= $(wildcard *.cu)
CUOBJS:= $(CUOBJS:.cu=.o)

SRC_INCLUDES:= -I/opt/nvidia/deepstream/deepstream-7.0/sources/includes -I/usr/local/cuda-$(CUDA_VER)/include

LIB:= libnvdsinfer_person.so

CFLAGS:= -Wall -std=c++11 -shared -fPIC -Wno-error=deprecated-declarations
COPTFLAGS:= -I/opt/nvidia/deepstream/deepstream-7.0/sources/includes -I/usr/local/cuda-$(CUDA_VER)/include

NVCC:= /usr/local/cuda-$(CUDA_VER)/bin/nvcc

all: $(LIB)

%.o: %.cpp
	g++ -c -o $@ $(CFLAGS) $(SRC_INCLUDES) $<

%.o: %.cu
	$(NVCC) -c -o $@ --compiler-options '-fPIC' $(COPTFLAGS) $<

$(LIB): $(OBJS) $(CUOBJS)
	g++ -o $@ $(OBJS) $(CUOBJS) -shared -Wl,--start-group -lnvinfer_plugin -lnvinfer -lnvparsers -L/usr/local/cuda-$(CUDA_VER)/lib64 -lcudart -lcublas -lstdc++fs -Wl,--end-group

clean:
	rm -rf $(LIB) *.o
