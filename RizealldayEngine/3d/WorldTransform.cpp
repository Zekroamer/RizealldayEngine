#include "3d/WorldTransform.h"
#include "base/DirectXCommon.h"

DirectXCommon* WorldTransform::sDxCommon_ = nullptr;

void WorldTransform::StaticInitialize(DirectXCommon* dxCommon) {
    sDxCommon_ = dxCommon;
}

void WorldTransform::Initialize() {
    matWorld = Mathematics::MakeIdentity4x4();
    data_.World = matWorld;
    data_.WVP = matWorld;
    data_.WorldInverseTranspose = matWorld;
    data_.UnjitteredWVP = matWorld;
    data_.PrevUnjitteredWVP = matWorld;
}

void WorldTransform::UpdateMatrix(const Matrix4x4& viewProjectionMatrix) {
    Matrix4x4 scaleMatrix = Mathematics::MakeScaleMatrix(scale);
    Matrix4x4 rotMatrix = rotationQuat.ToRotationMatrix4x4();
    Matrix4x4 transMatrix = Mathematics::MakeTranslateMatrix(translation);
    matWorld = Mathematics::Multiply(scaleMatrix, Mathematics::Multiply(rotMatrix, transMatrix));

    data_.World = matWorld;
    data_.WVP = Mathematics::Multiply(matWorld, viewProjectionMatrix);
    data_.WorldInverseTranspose = Mathematics::Transpose(Mathematics::Inverse(matWorld));
    data_.UnjitteredWVP = data_.WVP;
    data_.PrevUnjitteredWVP = data_.WVP;
}

void WorldTransform::UpdateMatrix(const Matrix4x4& viewProjectionMatrix, const Matrix4x4& unjitteredViewProjection,
    const Matrix4x4& prevWorldMatrix, const Matrix4x4& prevUnjitteredViewProjection) {
    Matrix4x4 scaleMatrix = Mathematics::MakeScaleMatrix(scale);
    Matrix4x4 rotMatrix = rotationQuat.ToRotationMatrix4x4();
    Matrix4x4 transMatrix = Mathematics::MakeTranslateMatrix(translation);
    matWorld = Mathematics::Multiply(scaleMatrix, Mathematics::Multiply(rotMatrix, transMatrix));

    data_.World = matWorld;
    data_.WVP = Mathematics::Multiply(matWorld, viewProjectionMatrix);
    data_.WorldInverseTranspose = Mathematics::Transpose(Mathematics::Inverse(matWorld));
    data_.UnjitteredWVP = Mathematics::Multiply(matWorld, unjitteredViewProjection);
    data_.PrevUnjitteredWVP = Mathematics::Multiply(prevWorldMatrix, prevUnjitteredViewProjection);
}

D3D12_GPU_VIRTUAL_ADDRESS WorldTransform::Upload() const {
    if (!sDxCommon_ || sDxCommon_->IsDeviceLost()) {
        return 0;
    }
    return sDxCommon_->UploadConstants(data_);
}
