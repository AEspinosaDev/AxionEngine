#pragma once
#include <Axion/Graphics/Subsystems/IRenderGraph.h>
#include <Render/DrawIndirect.h>
#include <Render/MaterialLibrary.h>
#include <Render/PassManager.h>
#include <Render/Rasterizer/RasterizerConfig.h>
#include <Render/Rasterizer/RasterizerResources.h>

AXION_NAMESPACE_BEGIN
namespace Core::Render {

struct CSMDraw {
    Graphics::RGResourceHandle textureHandle;
    u32                        shadowIndex;
};

class CSMPass : public IRenderPass
{
public:
    struct Config {
        IndirectCommandPayload indirectData;

        // Out RTOs
        SmallVector<CSMDraw, Rasterizer::Config::MAX_EXPECTED_CSM_COUNT> csmDraws;

        // In Buffers
        Rasterizer::Resources::GlobalBufferHandles inGlobalBufferHandles; ///< Geometry pages + materials (bindless, declared for the transitions)

        Graphics::RGResourceHandle inIndirectBufferHandle;
        Graphics::RGResourceHandle inCulledRedirectBufferHandle;

        Graphics::BufferSlice inInstanceListSlice; ///< Full sorted instance list (GPU culling off)
        bool                  useGPUCulling = false;

        // Resources
        Graphics::RHI::IDescriptorSet* transientDescriptorSet = nullptr;

        u32               materialPassSlot;
        IMaterialLibrary* matLib;
    };

    void registerShaders( Graphics::IShaderRegistry& /*shaders*/ ) override { /*NO OP*/ }
    void createPipelines( Graphics::IPipelineRegistry& /*pipelines*/ ) override { /*NO OP*/ }

    void addToGraph( Graphics::RenderGraphBuilder& builder, Config& seedData ) {

        builder.addPass<Config>( "CSM_Pass", seedData, []( Graphics::RenderPassBuilder& pb, Config& data ) {
                                    //RTOs
                                    for (size_t i = 0; i < data.csmDraws.size(); i++)
                                    {
                                        data.csmDraws[i].textureHandle     = pb.write( data.csmDraws[i].textureHandle, Graphics::RHI::ResourceState::DepthWrite );
                                    }
                                    //Global
                                    data.inGlobalBufferHandles.read( pb );
                                    //Indirect
                                    if(data.useGPUCulling)
                                        data.inIndirectBufferHandle       = pb.read( data.inIndirectBufferHandle, Graphics::RHI::ResourceState::IndirectArgument );
                                    if(data.useGPUCulling)
                                        data.inCulledRedirectBufferHandle = pb.read( data.inCulledRedirectBufferHandle, Graphics::RHI::ResourceState::ShaderResource ); },

                                 [this]( const Config& data, Graphics::RenderPassContext& ctx ) { this->execute( data, ctx ); } );
    }

private:
    void execute( const Config& data, Graphics::RenderPassContext& ctx ) {
        if ( !data.indirectData.shadowcommandBufferSlice.isValid() ) return;

        auto* cmd = ctx.cmd;

        // RenderMaterial
        const MaterialPassProfile& matPassProfile = data.matLib->getPassProfile( data.materialPassSlot );
        // Global Layout
        auto* gLayout = ctx.pipelines.getLayout( matPassProfile.layoutHandle );

        // Per CSM to compute. Need to reed trnasient ShadowCSM data
        for ( const auto csmDraw : data.csmDraws )
        {

            // RenderTargets
            auto* dsv = ctx.getTexture( csmDraw.textureHandle );

            // Begin Rendering
            Graphics::RHI::RenderingDesc info;
            info.renderArea             = dsv->getDescription().size.to2D();
            info.depthStencilAttachment = { .texture = dsv };
            ctx.cmd->beginRendering( info );

            // -----------------------------------------------------
            // BINDING GLOBAL RESOURCES (Space 0: frame data. Geometry & materials are bindless)
            // -----------------------------------------------------

            cmd->bindDescriptorSet( (u32)Rasterizer::Config::LayoutSetType::FrameBound, data.transientDescriptorSet, gLayout );

            // SPACE 1: instances to draw (culled list or the full sorted one)
            auto* ioSet = ctx.allocateSet( gLayout, Graphics::PassIO::SET_INDEX );
            if ( data.useGPUCulling )
                ioSet->attach( Graphics::PassIO::buffer( 0 ), Graphics::RHI::DescriptorType::SRV_Buffer, ctx.getBuffer( data.inCulledRedirectBufferHandle ) );
            else
                ioSet->attachBufferSlice( Graphics::PassIO::buffer( 0 ), Graphics::RHI::DescriptorType::SRV_Buffer, data.inInstanceListSlice );
            cmd->bindDescriptorSet( Graphics::PassIO::SET_INDEX, ioSet, gLayout );

            // -----------------------------------------------------
            // 3. DISPATCH LOOP
            // -----------------------------------------------------

            // Commands: GPU copy filled by the culling, or the CPU upload slice (instance counts already written)
            auto* argBuffer = data.useGPUCulling ? ctx.getBuffer( data.inIndirectBufferHandle ) : data.indirectData.shadowcommandBufferSlice.container;
            u64   argOffset = data.useGPUCulling ? 0 : data.indirectData.shadowcommandBufferSlice.offset; // Here we need offset, which is numInstances * i + 1, because 0 is camera

            // Cache PSO
            Graphics::PipelineHandle currentPsoHandle;
            for ( const auto& batch : data.indirectData.batches )
            {
                if ( batch.drawCount == 0 )
                    continue;

                Graphics::PipelineHandle psoHandle = data.matLib->getPipelineHandle( batch.psoBundleID, data.materialPassSlot );
                if ( !psoHandle.isValid() )
                    continue;

                if ( currentPsoHandle != psoHandle )
                {
                    auto* pso = ctx.pipelines.getMeshPipeline( psoHandle );
                    cmd->bindMeshPipeline( pso );
                    currentPsoHandle = psoHandle;
                }

                const u32 meshletConeCulling  = data.matLib->getBundleRenderState( batch.psoBundleID ).cullMode == Graphics::CullMode::Front ? 1u : 0u;
                u32       packedPushConstant = ( meshletConeCulling << 16 ) | ( csmDraw.shadowIndex & 0xFFFFu );

                cmd->pushConstants( packedPushConstant, 1 ); // Offset 1: baseInstanceID (offset 0) is written by the command signature

                cmd->dispatchMeshIndirect( argBuffer, argOffset + batch.bufferOffset, batch.drawCount );
            }

            cmd->endRendering();
        }
    }
};

} // namespace Core::Render
AXION_NAMESPACE_END