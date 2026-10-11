# Configure Sources
set(MAIN_SOURCES 


  ${SRC_DIR}/Core/Main.cpp
  ${SRC_DIR}/Core/Main.h
  


  ${SRC_DIR}/Core/Config/ConfigurationManager.cpp
  ${SRC_DIR}/Core/Config/ConfigurationManager.h
  ${SRC_DIR}/Core/Config/ConfigFileParser.cpp
  ${SRC_DIR}/Core/Config/ConfigFileParser.h
  ${SRC_DIR}/Core/Config/Config.cpp
  ${SRC_DIR}/Core/Config/Config.h
  ${SRC_DIR}/Core/Config/ConfigDefaults.cpp
  ${SRC_DIR}/Core/Config/ConfigDefaults.h


  ${SRC_DIR}/Core/RPC/RPCManager.cpp
  ${SRC_DIR}/Core/RPC/RPCManager.h
  ${SRC_DIR}/Core/RPC/RPCHandlerHelper.cpp
  ${SRC_DIR}/Core/RPC/RPCHandlerHelper.h
  ${SRC_DIR}/Core/RPC/APIStatusCode.cpp
  ${SRC_DIR}/Core/RPC/APIStatusCode.h
  ${SRC_DIR}/Core/RPC/StaticRoutes.cpp
  ${SRC_DIR}/Core/RPC/StaticRoutes.h
  ${SRC_DIR}/Core/RPC/ManagerTaskData.cpp
  ${SRC_DIR}/Core/RPC/ManagerTaskData.h
  ${SRC_DIR}/Core/RPC/SafeClient.cpp
  ${SRC_DIR}/Core/RPC/SafeClient.h


  ${SRC_DIR}/Core/Simulator/RPC/SimulationRPCInterface.cpp
  ${SRC_DIR}/Core/Simulator/RPC/SimulationRPCInterface.h
  ${SRC_DIR}/Core/Simulator/RPC/GeometryRPCInterface.cpp
  ${SRC_DIR}/Core/Simulator/RPC/GeometryRPCInterface.h
  ${SRC_DIR}/Core/Simulator/RPC/ModelRPCInterface.cpp
  ${SRC_DIR}/Core/Simulator/RPC/ModelRPCInterface.h
  ${SRC_DIR}/Core/Simulator/Engine.cpp
  ${SRC_DIR}/Core/Simulator/Engine.h
  ${SRC_DIR}/Core/Simulator/EngineController.cpp
  ${SRC_DIR}/Core/Simulator/EngineController.h
  ${SRC_DIR}/Core/Simulator/Geometries/Geometry.cpp
  ${SRC_DIR}/Core/Simulator/Geometries/Geometry.h
  ${SRC_DIR}/Core/Simulator/Geometries/Sphere.cpp
  ${SRC_DIR}/Core/Simulator/Geometries/Sphere.h
  ${SRC_DIR}/Core/Simulator/Geometries/Cylinder.cpp
  ${SRC_DIR}/Core/Simulator/Geometries/Cylinder.h
  ${SRC_DIR}/Core/Simulator/Geometries/Box.cpp
  ${SRC_DIR}/Core/Simulator/Geometries/Box.h
  ${SRC_DIR}/Core/Simulator/Geometries/VecTools.cpp
  ${SRC_DIR}/Core/Simulator/Geometries/VecTools.h
  ${SRC_DIR}/Core/Simulator/Geometries/Wedge.cpp
  ${SRC_DIR}/Core/Simulator/Geometries/Wedge.h
  ${SRC_DIR}/Core/Simulator/BrainRegion/BrainRegion.h
  ${SRC_DIR}/Core/Simulator/Distributions/TruncNorm.cpp
  ${SRC_DIR}/Core/Simulator/Distributions/TruncNorm.h
  ${SRC_DIR}/Core/Simulator/Distributions/Distribution.cpp
  ${SRC_DIR}/Core/Simulator/Distributions/Distribution.h
  ${SRC_DIR}/Core/Simulator/Distributions/Generic.cpp
  ${SRC_DIR}/Core/Simulator/Distributions/Generic.h
  ${SRC_DIR}/Core/Simulator/Receptors/Receptor.cpp
  ${SRC_DIR}/Core/Simulator/Receptors/Receptor.h
  ${SRC_DIR}/Core/Simulator/Receptors/AMPAReceptor.cpp
  ${SRC_DIR}/Core/Simulator/Receptors/AMPAReceptor.h
  ${SRC_DIR}/Core/Simulator/Receptors/NMDAReceptor.cpp
  ${SRC_DIR}/Core/Simulator/Receptors/NMDAReceptor.h
  ${SRC_DIR}/Core/Simulator/Structs/Simulation.cpp
  ${SRC_DIR}/Core/Simulator/Structs/Simulation.h
  ${SRC_DIR}/Core/Simulator/Structs/BoundingBox.cpp
  ${SRC_DIR}/Core/Simulator/Structs/BoundingBox.h
  ${SRC_DIR}/Core/Simulator/Structs/BS.cpp
  ${SRC_DIR}/Core/Simulator/Structs/BS.h
  ${SRC_DIR}/Core/Simulator/Structs/SC.cpp
  ${SRC_DIR}/Core/Simulator/Structs/SC.h
  ${SRC_DIR}/Core/Simulator/Structs/LIFC.cpp
  ${SRC_DIR}/Core/Simulator/Structs/LIFC.h
  ${SRC_DIR}/Core/Simulator/Structs/ModelFile.h
  ${SRC_DIR}/Core/Simulator/Structs/Staple.cpp
  ${SRC_DIR}/Core/Simulator/Structs/Staple.h
  ${SRC_DIR}/Core/Simulator/Structs/Receptor.cpp
  ${SRC_DIR}/Core/Simulator/Structs/Receptor.h
  ${SRC_DIR}/Core/Simulator/Structs/PatchClampDAC.cpp
  ${SRC_DIR}/Core/Simulator/Structs/PatchClampDAC.h
  ${SRC_DIR}/Core/Simulator/Structs/PatchClampADC.cpp
  ${SRC_DIR}/Core/Simulator/Structs/PatchClampADC.h
  ${SRC_DIR}/Core/Simulator/Structs/SignalFunctions.cpp
  ${SRC_DIR}/Core/Simulator/Structs/SignalFunctions.h
  ${SRC_DIR}/Core/Simulator/Structs/Neuron.cpp
  ${SRC_DIR}/Core/Simulator/Structs/Neuron.h
  ${SRC_DIR}/Core/Simulator/Structs/NeuralCircuit.cpp
  ${SRC_DIR}/Core/Simulator/Structs/NeuralCircuit.h
  ${SRC_DIR}/Core/Simulator/Structs/RecordingElectrode.h
  ${SRC_DIR}/Core/Simulator/Structs/RecordingElectrode.cpp
  ${SRC_DIR}/Core/Simulator/Structs/CalciumImaging.h
  ${SRC_DIR}/Core/Simulator/Structs/CalciumImaging.cpp
  ${SRC_DIR}/Core/Simulator/Structs/SynTrQuantalRelease.h
  ${SRC_DIR}/Core/Simulator/Structs/SynTrQuantalRelease.cpp
  ${SRC_DIR}/Core/Simulator/Updaters/Staple.cpp
  ${SRC_DIR}/Core/Simulator/Updaters/Staple.h
  ${SRC_DIR}/Core/Simulator/Updaters/Receptor.cpp
  ${SRC_DIR}/Core/Simulator/Updaters/Receptor.h
  ${SRC_DIR}/Core/Simulator/Updaters/PatchClampDAC.cpp
  ${SRC_DIR}/Core/Simulator/Updaters/PatchClampDAC.h
  ${SRC_DIR}/Core/Simulator/Updaters/PatchClampADC.cpp
  ${SRC_DIR}/Core/Simulator/Updaters/PatchClampADC.h
  ${SRC_DIR}/Core/Simulator/BallAndStick/BSNeuron.h
  ${SRC_DIR}/Core/Simulator/BallAndStick/BSNeuron.cpp
  ${SRC_DIR}/Core/Simulator/BallAndStick/BSAlignedNC.h
  ${SRC_DIR}/Core/Simulator/BallAndStick/BSAlignedNC.cpp
  ${SRC_DIR}/Core/Simulator/BallAndStick/BSMorphology.h
  ${SRC_DIR}/Core/Simulator/BallAndStick/BSMorphology.cpp
  ${SRC_DIR}/Core/Simulator/BallAndStick/BSAlignedBrainRegion.cpp
  ${SRC_DIR}/Core/Simulator/BallAndStick/BSAlignedBrainRegion.h
  ${SRC_DIR}/Core/Simulator/BallAndStick/BSAlignedNCRandomUniform.cpp
  ${SRC_DIR}/Core/Simulator/BallAndStick/BSAlignedNCRandomUniform.h
  ${SRC_DIR}/Core/Simulator/SimpleCompartmental/SCNeuron.h
  ${SRC_DIR}/Core/Simulator/SimpleCompartmental/SCNeuron.cpp
  ${SRC_DIR}/Core/Simulator/LIFCompartmental/LIFCNeuron.h
  ${SRC_DIR}/Core/Simulator/LIFCompartmental/LIFCNeuron.cpp

  ${SRC_DIR}/Core/Util/JSONHelpers.cpp
  ${SRC_DIR}/Core/Util/JSONHelpers.h
  ${SRC_DIR}/Core/Util/LogLogo.cpp
  ${SRC_DIR}/Core/Util/LogLogo.h
  ${SRC_DIR}/Core/Util/SafeContainers.h
  ${SRC_DIR}/Core/Util/StoragePaths.cpp
  ${SRC_DIR}/Core/Util/Blender.cpp
  ${SRC_DIR}/Core/Util/StoragePaths.h
  ${SRC_DIR}/Core/Util/Metadata.cpp
  ${SRC_DIR}/Core/Util/Metadata.h
  ${SRC_DIR}/Core/Util/SHA256.cpp
  ${SRC_DIR}/Core/Util/SHA256.h

  ${SRC_DIR}/Core/Management/ManagementRPCInterface.cpp
  ${SRC_DIR}/Core/Management/ManagementRPCInterface.h
  ${SRC_DIR}/Core/Management/StorageRPCInterface.cpp
  ${SRC_DIR}/Core/Management/StorageRPCInterface.h



  ${SRC_DIR}/Core/Profiling/ProfilingManager.cpp
  ${SRC_DIR}/Core/Profiling/ProfilingManager.h


  ${SRC_DIR}/Core/Netmorph/NetmorphParameters.cpp
  ${SRC_DIR}/Core/Netmorph/NetmorphParameters.h
  ${SRC_DIR}/Core/Netmorph/NetmorphRPCInterface.cpp
  ${SRC_DIR}/Core/Netmorph/NetmorphRPCInterface.h
  ${SRC_DIR}/Core/Netmorph/NetmorphManagerThread.cpp
  ${SRC_DIR}/Core/Netmorph/NetmorphManagerThread.h


  ${SRC_DIR}/Core/VSDA/VSDARPCInterface.cpp
  ${SRC_DIR}/Core/VSDA/VSDARPCInterface.h
  ${SRC_DIR}/Core/VSDA/RenderPool.cpp
  ${SRC_DIR}/Core/VSDA/RenderPool.h
  ${SRC_DIR}/Core/VSDA/RPCRoutes/EM.cpp
  ${SRC_DIR}/Core/VSDA/RPCRoutes/EM.h
  ${SRC_DIR}/Core/VSDA/RPCRoutes/Ca.cpp
  ${SRC_DIR}/Core/VSDA/RPCRoutes/Ca.h
  ${SRC_DIR}/Core/VSDA/EM/EMRenderer.cpp
  ${SRC_DIR}/Core/VSDA/EM/EMRenderer.h
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/EMSubRegion.cpp
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/EMSubRegion.h
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/VoxelArrayGenerator.cpp
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/VoxelArrayGenerator.h
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/TearGenerator.cpp
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/TearGenerator.h
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/VoxelArrayRenderer.cpp
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/VoxelArrayRenderer.h
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/LegacySliceGenerator.cpp
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/LegacySliceGenerator.h
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/Structs/MicroscopeParameters.cpp
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/Structs/MicroscopeParameters.h
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/Structs/VoxelArray.cpp
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/Structs/VoxelArray.h
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/Structs/VSDAData.cpp
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/Structs/VSDAData.h
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/Structs/SubRegion.cpp
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/Structs/SubRegion.h
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/ImageProcessorPool/ImageProcessorPool.cpp
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/ImageProcessorPool/ImageProcessorPool.h
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/ImageProcessorPool/iir_gauss_blur.h
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/ImageProcessorPool/Image.cpp
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/ImageProcessorPool/Image.h
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/ImageProcessorPool/ProcessingTask.cpp
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/ImageProcessorPool/ProcessingTask.h

  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/ImageProcessorPool/SegmentationCompression.h
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/ImageProcessorPool/SegmentationCompression.cpp
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/ImageProcessorPool/seung_compress_segmentation.h
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/ImageProcessorPool/seung_compress_segmentation.cc

  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/ArrayGeneratorPool/ArrayGeneratorPool.cpp
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/ArrayGeneratorPool/ArrayGeneratorPool.h
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/ArrayGeneratorPool/Task.cpp
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/ArrayGeneratorPool/Task.h
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/ShapeToVoxel/ShapeToVoxel.cpp
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/ShapeToVoxel/ShapeToVoxel.h
  ${SRC_DIR}/Core/VSDA/EM/NeuroglancerConversionPool/NeuroglancerConverter.cpp
  ${SRC_DIR}/Core/VSDA/EM/NeuroglancerConversionPool/NeuroglancerConverter.h
  ${SRC_DIR}/Core/VSDA/EM/NeuroglancerConversionPool/IgneousPipeline.cpp
  ${SRC_DIR}/Core/VSDA/EM/NeuroglancerConversionPool/IgneousPipeline.h
  ${SRC_DIR}/Core/VSDA/EM/NeuroglancerConversionPool/ConversionPool/ConversionPool.cpp
  ${SRC_DIR}/Core/VSDA/EM/NeuroglancerConversionPool/ConversionPool/ConversionPool.h
  ${SRC_DIR}/Core/VSDA/EM/NeuroglancerConversionPool/ConversionPool/Image.cpp
  ${SRC_DIR}/Core/VSDA/EM/NeuroglancerConversionPool/ConversionPool/Image.h
  ${SRC_DIR}/Core/VSDA/EM/NeuroglancerConversionPool/ConversionPool/ProcessingTask.cpp
  ${SRC_DIR}/Core/VSDA/EM/NeuroglancerConversionPool/ConversionPool/ProcessingTask.h

  ${SRC_DIR}/Core/VSDA/EM/MeshGenerator/MC.h
  ${SRC_DIR}/Core/VSDA/EM/MeshGenerator/MarchingCubes.h
  ${SRC_DIR}/Core/VSDA/EM/MeshGenerator/MarchingCubes.cpp
  ${SRC_DIR}/Core/VSDA/EM/MeshGenerator/MarchingCubesLookupTable.h
  ${SRC_DIR}/Core/VSDA/EM/MeshGenerator/MeshCombiner.h
  ${SRC_DIR}/Core/VSDA/EM/MeshGenerator/MeshCombiner.cpp
  ${SRC_DIR}/Core/VSDA/EM/MeshGenerator/MeshGeneratorPool.h
  ${SRC_DIR}/Core/VSDA/EM/MeshGenerator/MeshGeneratorPool.cpp
  ${SRC_DIR}/Core/VSDA/EM/MeshGenerator/MeshingStage.h
  ${SRC_DIR}/Core/VSDA/EM/MeshGenerator/MeshingStage.cpp
  ${SRC_DIR}/Core/VSDA/EM/MeshGenerator/MeshTask.h
  ${SRC_DIR}/Core/VSDA/EM/MeshGenerator/OBJWriter.h
  
  ${SRC_DIR}/Core/VSDA/Common/Structs/ScanRegion.cpp
  ${SRC_DIR}/Core/VSDA/Common/Structs/ScanRegion.h
  ${SRC_DIR}/Core/VSDA/Common/Structs/WorldInfo.cpp
  ${SRC_DIR}/Core/VSDA/Common/Structs/WorldInfo.h
  ${SRC_DIR}/Core/VSDA/DebugHelpers/MeshBuilder.cpp
  ${SRC_DIR}/Core/VSDA/DebugHelpers/MeshBuilder.h
  ${SRC_DIR}/Core/VSDA/DebugHelpers/MeshConversionHelpers.cpp
  ${SRC_DIR}/Core/VSDA/DebugHelpers/MeshConversionHelpers.h
  ${SRC_DIR}/Core/VSDA/Ca/CaRenderer.cpp
  ${SRC_DIR}/Core/VSDA/Ca/CaRenderer.h
  ${SRC_DIR}/Core/VSDA/Ca/VoxelSubsystem/CaSubRegionRenderer.cpp
  ${SRC_DIR}/Core/VSDA/Ca/VoxelSubsystem/CaSubRegionRenderer.h
  ${SRC_DIR}/Core/VSDA/Ca/VoxelSubsystem/CaVoxelArrayGenerator.cpp
  ${SRC_DIR}/Core/VSDA/Ca/VoxelSubsystem/CaVoxelArrayGenerator.h
  ${SRC_DIR}/Core/VSDA/Ca/VoxelSubsystem/CaVoxelArrayRenderer.cpp
  ${SRC_DIR}/Core/VSDA/Ca/VoxelSubsystem/CaVoxelArrayRenderer.h
  ${SRC_DIR}/Core/VSDA/Ca/VoxelSubsystem/Structs/CaMicroscopeParameters.cpp
  ${SRC_DIR}/Core/VSDA/Ca/VoxelSubsystem/Structs/CaMicroscopeParameters.h
  ${SRC_DIR}/Core/VSDA/Ca/VoxelSubsystem/Structs/CaVoxelArray.cpp
  ${SRC_DIR}/Core/VSDA/Ca/VoxelSubsystem/Structs/CaVoxelArray.h
  ${SRC_DIR}/Core/VSDA/Ca/VoxelSubsystem/Structs/CaData.cpp
  ${SRC_DIR}/Core/VSDA/Ca/VoxelSubsystem/Structs/CaData.h
  ${SRC_DIR}/Core/VSDA/Ca/VoxelSubsystem/Structs/CaSubRegion.cpp
  ${SRC_DIR}/Core/VSDA/Ca/VoxelSubsystem/Structs/CaSubRegion.h
  ${SRC_DIR}/Core/VSDA/Ca/VoxelSubsystem/ImageProcessorPool/ImageProcessorPool.cpp
  ${SRC_DIR}/Core/VSDA/Ca/VoxelSubsystem/ImageProcessorPool/ImageProcessorPool.h
  ${SRC_DIR}/Core/VSDA/Ca/VoxelSubsystem/ImageProcessorPool/Image.cpp
  ${SRC_DIR}/Core/VSDA/Ca/VoxelSubsystem/ImageProcessorPool/Image.h
  ${SRC_DIR}/Core/VSDA/Ca/VoxelSubsystem/ImageProcessorPool/ProcessingTask.cpp
  ${SRC_DIR}/Core/VSDA/Ca/VoxelSubsystem/ImageProcessorPool/ProcessingTask.h

  ${SRC_DIR}/Core/VSDA/Ca/VoxelSubsystem/ArrayGeneratorPool/ArrayGeneratorPool.cpp
  ${SRC_DIR}/Core/VSDA/Ca/VoxelSubsystem/ArrayGeneratorPool/ArrayGeneratorPool.h
  ${SRC_DIR}/Core/VSDA/Ca/VoxelSubsystem/ArrayGeneratorPool/Task.cpp
  ${SRC_DIR}/Core/VSDA/Ca/VoxelSubsystem/ArrayGeneratorPool/Task.h
  ${SRC_DIR}/Core/VSDA/Ca/VoxelSubsystem/ShapeToVoxel/ShapeToVoxel.cpp
  ${SRC_DIR}/Core/VSDA/Ca/VoxelSubsystem/ShapeToVoxel/ShapeToVoxel.h
  ${SRC_DIR}/Core/VSDA/Ca/VoxelSubsystem/ShapeToVoxel/CalciumConcentration.cpp
  ${SRC_DIR}/Core/VSDA/Ca/VoxelSubsystem/ShapeToVoxel/CalciumConcentration.h



  ${SRC_DIR}/Core/Visualizer/VisualizerRPCInterface.cpp
  ${SRC_DIR}/Core/Visualizer/VisualizerRPCInterface.h
  ${SRC_DIR}/Core/Visualizer/Visualizer.cpp
  ${SRC_DIR}/Core/Visualizer/Visualizer.h
  ${SRC_DIR}/Core/Visualizer/MeshRenderer.cpp
  ${SRC_DIR}/Core/Visualizer/MeshRenderer.h
  ${SRC_DIR}/Core/Visualizer/MeshBuilder.cpp
  ${SRC_DIR}/Core/Visualizer/MeshBuilder.h
  ${SRC_DIR}/Core/Visualizer/VisualizerParameters.cpp
  ${SRC_DIR}/Core/Visualizer/VisualizerParameters.h
  ${SRC_DIR}/Core/Visualizer/VisualizerPool.cpp
  ${SRC_DIR}/Core/Visualizer/VisualizerPool.h
  ${SRC_DIR}/Core/Visualizer/ImageProcessorPool/Image.h
  ${SRC_DIR}/Core/Visualizer/ImageProcessorPool/Image.cpp
  ${SRC_DIR}/Core/Visualizer/ImageProcessorPool/ImageProcessorPool.h
  ${SRC_DIR}/Core/Visualizer/ImageProcessorPool/ImageProcessorPool.cpp
  ${SRC_DIR}/Core/Visualizer/ImageProcessorPool/ProcessingTask.h
  ${SRC_DIR}/Core/Visualizer/ImageProcessorPool/ProcessingTask.cpp

)
 
set(UNITTEST_SOURCES

  # Test kit (test-only: never added to the library). See TestUtil/README.md
  ${SRC_DIR}/Core/TestUtil/TestUtil.test.cpp

  # VSDA EM data layer (dev_frame NT-13)
  ${SRC_DIR}/Core/VSDA/Common/Structs/ScanRegion.test.cpp
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/Structs/VoxelArray.test.cpp
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/ShapeToVoxel/ShapeToVoxel.test.cpp
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/TearGenerator.test.cpp
  ${SRC_DIR}/Core/VSDA/EM/NeuroglancerConversionPool/NeuroglancerConverter.test.cpp
  ${SRC_DIR}/Core/VSDA/EM/NeuroglancerConversionPool/NeuroglancerConverterPipeline.test.cpp
  ${SRC_DIR}/Core/VSDA/EM/NeuroglancerConversionPool/IgneousPipeline.test.cpp
  ${SRC_DIR}/Core/VSDA/EM/NeuroglancerConversionPool/ConversionPool/ConversionPool.test.cpp
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/VoxelArrayRenderer.test.cpp
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/VoxelArrayGenerator.test.cpp
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/ImageProcessorPool/ImageProcessorPool.test.cpp
  ${SRC_DIR}/Core/VSDA/EM/VoxelSubsystem/ImageProcessorPool/SegmentationCompression.test.cpp

  ${SRC_DIR}/Core/Simulator/Geometries/Box.test.cpp
  ${SRC_DIR}/Core/Simulator/Geometries/Cylinder.test.cpp
  ${SRC_DIR}/Core/Simulator/Geometries/Sphere.test.cpp
  ${SRC_DIR}/Core/Simulator/Geometries/VecTools.test.cpp

  ${SRC_DIR}/Core/Simulator/Distributions/TruncNorm.test.cpp
  ${SRC_DIR}/Core/Simulator/Distributions/Generic.test.cpp

  ${SRC_DIR}/Core/Simulator/BallAndStick/BSNeuron.test.cpp
  ${SRC_DIR}/Core/Simulator/BallAndStick/BSAlignedNC.test.cpp
  ${SRC_DIR}/Core/Simulator/BallAndStick/BSAlignedNCRandomUniform.test.cpp
  ${SRC_DIR}/Core/Simulator/BallAndStick/BSMorphology.test.cpp

  ${SRC_DIR}/Core/Simulator/Receptors/NMDAReceptor.test.cpp
  ${SRC_DIR}/Core/Simulator/Structs/SimulationReceptorStrength.test.cpp
  ${SRC_DIR}/Core/Simulator/Structs/SimulationNetmorphReceptor.test.cpp
  ${SRC_DIR}/Core/Simulator/Receptors/Receptor.test.cpp
  
  ${SRC_DIR}/Core/Simulator/Structs/SignalFunctions.test.cpp
  ${SRC_DIR}/Core/Simulator/Structs/ModelSave.test.cpp
  ${SRC_DIR}/Core/Simulator/Structs/ModelFormat.test.cpp
  ${SRC_DIR}/Core/Simulator/LIFCompartmental/LIFCNeuron.test.cpp
  ${SRC_DIR}/Core/Simulator/Structs/STDP.test.cpp
  ${SRC_DIR}/Core/Netmorph/NetmorphConversion.test.cpp
  ${SRC_DIR}/Core/Util/Metadata.test.cpp
  ${SRC_DIR}/Core/Simulator/Structs/SynTrQuantalRelease.test.cpp
  # Rewritten for the current Simulation API (AddCircuit/AddRegion by reference, IDs).
  ${SRC_DIR}/Core/Simulator/Structs/Simulation.test.cpp
  ${SRC_DIR}/Core/Simulator/Structs/SimulationBuild.test.cpp
  ${SRC_DIR}/Core/Simulator/Structs/SimulationRun.test.cpp
  ${SRC_DIR}/Core/Simulator/Structs/RecordingElectrode.test.cpp
  ${SRC_DIR}/Core/Simulator/RPC/GeometryRPCInterface.test.cpp
  ${SRC_DIR}/Core/Simulator/RPC/ModelRPCInterface.test.cpp
  ${SRC_DIR}/Core/RPC/RPCHandlerHelper.test.cpp
  ${SRC_DIR}/Core/RPC/RPCManager.test.cpp
)

# Configure test binaries
set(TEST_BINS

    BrainGenix-NES.test
)

# Create Main Library
# Everything except main() (Main.cpp), so that a program linking the library,
# such as the unit-test binary, uses its own main().
set(LIBRARY_SOURCES ${MAIN_SOURCES})
list(REMOVE_ITEM LIBRARY_SOURCES ${SRC_DIR}/Core/Main.cpp)
add_library(${PROJECT_LIBRARY_NAME} STATIC ${LIBRARY_SOURCES})
target_compile_features(${PROJECT_LIBRARY_NAME} PRIVATE cxx_std_17)

target_link_libraries(${PROJECT_LIBRARY_NAME} PRIVATE 
    nlohmann_json::nlohmann_json
    # Boost::program_options
    rpclib::rpc
    ${CMAKE_THREAD_LIBS_INIT}
    unofficial::noise::noise-static
    stduuid

    NESRenderer
    VersioningSystem
    CompileTimeStamp
    CompilePlatformInfo

    NetmorphCMake
)
target_include_directories(${PROJECT_LIBRARY_NAME} PUBLIC ${SRC_DIR}/Core)
target_include_directories(${PROJECT_LIBRARY_NAME} PRIVATE ${CPP_BASE64_INCLUDE_DIRS})


# Create Main Executable
add_executable(${PROJECT_NAME} ${MAIN_SOURCES})
set(EXECUTABLE_TYPE "Binary")
target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_17)

target_link_libraries(${PROJECT_NAME} PRIVATE 
    nlohmann_json::nlohmann_json
    # Boost::program_options
    rpclib::rpc
    ${CMAKE_THREAD_LIBS_INIT}
    ZLIB::ZLIB
    unofficial::noise::noise-static
    stduuid

    NESRenderer
    VersioningSystem
    CompileTimeStamp
    CompilePlatformInfo

    NetmorphCMake
)
target_include_directories(${PROJECT_NAME} PUBLIC ${SRC_DIR}/Core)
target_include_directories(${PROJECT_NAME} PRIVATE ${CPP_BASE64_INCLUDE_DIRS})
target_include_directories(${PROJECT_NAME} PRIVATE ${GZIP_HPP_INCLUDE_DIRS})

## -- IMPORTANT -- | !FOR REDUCED THREADING DEBUGGING, UNCOMMENT LINE BELOW, OTHERWISE LEAVE COMMENTED OUT! | -- IMPORTANT -- ##
# target_compile_definitions(${PROJECT_NAME} PRIVATE REDUCED_THREADING_DEBUG=1)
## -- END REDUCED THREADING COMMENT -- ##


# Configure testing.
# The unit tests (UNITTEST_SOURCES) are built by default into one GoogleTest
# binary, Build/BrainGenix-NES.test, and run with ctest (Tools/Test.sh, also
# the CI Test stage). Configure with -D BG_NES_BUILD_TESTS=OFF to skip them.
option(BG_NES_BUILD_TESTS "Build the NES unit tests" ON)
if (BG_NES_BUILD_TESTS)
    include(GoogleTest)

    message(STATUS "Testing enabled. Building test binaries ...")
    add_executable(${TEST_BINS} ${UNITTEST_SOURCES})
    target_compile_features(${TEST_BINS} PRIVATE cxx_std_17)

    target_link_libraries(${TEST_BINS} PRIVATE
        ${PROJECT_LIBRARY_NAME}
        GTest::gtest
        GTest::gtest_main
        nlohmann_json::nlohmann_json
        rpclib::rpc
        ${CMAKE_THREAD_LIBS_INIT}
        ZLIB::ZLIB
        unofficial::noise::noise-static
        stduuid

        NESRenderer
        VersioningSystem
        CompileTimeStamp
        CompilePlatformInfo

        NetmorphCMake
    )
    target_include_directories(${TEST_BINS} PUBLIC ${SRC_DIR}/Core)
    target_include_directories(${TEST_BINS} PRIVATE ${CPP_BASE64_INCLUDE_DIRS})
    target_include_directories(${TEST_BINS} PRIVATE ${GZIP_HPP_INCLUDE_DIRS})

    # Coverage instrumentation: --coverage on compile and link for the library and the test binary.
    # -O0 keeps line counts faithful. Controlled by the NES_COVERAGE option (off by default).
    if(NES_COVERAGE)
        message(STATUS "Code coverage enabled (--coverage -O0 -g) for ${PROJECT_LIBRARY_NAME} and ${TEST_BINS}")
        foreach(COVERAGE_TARGET ${PROJECT_LIBRARY_NAME} ${TEST_BINS})
            target_compile_options(${COVERAGE_TARGET} PRIVATE --coverage -O0 -g)
            target_link_options(${COVERAGE_TARGET} PRIVATE --coverage)
        endforeach()
    endif()

    # known_bug convention (dev_frame D8): a test whose suite name ends in KnownBug is
    # registered with the ctest label known_bug. `ctest -LE known_bug` is the gate,
    # `ctest -L known_bug` lists them. See TestUtil/README.md.
    # Every discovered test gets a ctest TIMEOUT (dev_frame NT-24, #146): a hung test (for example the
    # ~RPCManager hang, #105) must fail the run instead of holding its sockets for hours.
    # ctest kills the test process at the limit and reports "Timeout" as a failure.
    # Override with -D NES_TEST_TIMEOUT_SECONDS=<n> at configure time; raise a single slow test with
    # set_tests_properties(<name> PROPERTIES TIMEOUT <n>) rather than the global value.
    set(NES_TEST_TIMEOUT_SECONDS 60 CACHE STRING "Per-test ctest TIMEOUT in seconds")
    gtest_discover_tests(${TEST_BINS}
        TEST_FILTER "-*KnownBug.*"
        PROPERTIES TIMEOUT ${NES_TEST_TIMEOUT_SECONDS}
        DISCOVERY_TIMEOUT 60
    )
    gtest_discover_tests(${TEST_BINS}
        TEST_FILTER "*KnownBug.*"
        PROPERTIES LABELS known_bug TIMEOUT ${NES_TEST_TIMEOUT_SECONDS}
        DISCOVERY_TIMEOUT 60
    )
endif()
